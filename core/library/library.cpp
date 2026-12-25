#include "library.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QLoggingCategory>
#include <QSqlError>
#include <QSqlQuery>
#include <QSysInfo>
#include <QUuid>
#include <QVariant>

namespace visualis {

namespace {

Q_LOGGING_CATEGORY(lcLibrary, "visualis.library")

// Stamped into every library file (SQLite's application_id) so Visualis never migrates some
// other program's database by mistake. ASCII "VISL".
constexpr int kApplicationId = 0x5649534C;

const char *kDatabaseFile = "library.sqlite";
const char *kMediaFolder = "media";
const char *kLockFile = "library.lock";

struct Step {
    bool ok = true;
    QString error;
};

Step exec(QSqlDatabase &db, const QString &sql, QVariant *firstValue = nullptr)
{
    QSqlQuery q(db);
    if (!q.exec(sql))
        return {false, q.lastError().text()};
    if (firstValue)
        *firstValue = q.next() ? q.value(0) : QVariant();
    return {};
}

bool isSqliteFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    return f.read(16) == QByteArray("SQLite format 3\0", 16);
}

Library::OpenResult failure(Library::OpenError error, const QString &message)
{
    Library::OpenResult r;
    r.error = error;
    r.message = message;
    return r;
}

// Takes library.lock in `root`, or fills `refused` with why not. Stale only when the process
// that took it is gone, never by age, so a crashed Visualis's lock is taken over (#109).
std::unique_ptr<QLockFile> lockFolder(const QString &root, Library::OpenResult &refused)
{
    using E = Library::OpenError;
    auto lock = std::make_unique<QLockFile>(QDir(root).filePath(kLockFile));
    lock->setStaleLockTime(0);
    if (lock->tryLock(0))
        return lock;
    QString host;
    if (lock->error() != QLockFile::LockFailedError)
        refused = failure(E::CannotCreate, QStringLiteral("Can't lock the library folder %1.").arg(root));
    else if (lock->getLockInfo(nullptr, &host, nullptr) && !host.isEmpty() && host != QSysInfo::machineHostName())
        // A folder synced between Macs: that lock is never taken over from here.
        refused = failure(E::InUse, QStringLiteral("This library is open in Visualis on %1. If that Mac isn't running "
                                                   "Visualis, delete library.lock in the library folder.").arg(host));
    else
        refused = failure(E::InUse, QStringLiteral("This library is open in another Visualis window."));
    return nullptr;
}

// Opens or creates the database on an existing connection and migrates it. Returns an error
// result, or a result with error None and no library (the caller builds the Library).
Library::OpenResult prepare(const QString &connectionName, const QString &dbPath, bool existed,
                            const std::vector<Migration> &migrations)
{
    using E = Library::OpenError;
    QSqlDatabase db = QSqlDatabase::database(connectionName, false);
    if (!db.open())
        return failure(E::CannotCreate, QStringLiteral("Can't open %1: %2").arg(dbPath, db.lastError().text()));

    QVariant appId, version, tables;
    if (Step s = exec(db, "PRAGMA application_id", &appId); !s.ok)
        return failure(E::Corrupt, QStringLiteral("%1 can't be read as a database: %2").arg(dbPath, s.error));
    exec(db, "PRAGMA user_version", &version);
    exec(db, "SELECT count(*) FROM sqlite_schema", &tables);
    const bool empty = version.toInt() == 0 && tables.toInt() == 0;

    if (existed && !empty && appId.toInt() != kApplicationId)
        return failure(E::NotALibrary, QStringLiteral("%1 is a database from another program, not a Visualis library. "
                                                      "It was left unchanged.").arg(dbPath));
    if (existed && !empty) {
        QVariant result;
        Step s = exec(db, "PRAGMA integrity_check", &result);
        if (!s.ok || result.toString() != "ok")
            return failure(E::Corrupt, QStringLiteral("%1 failed its integrity check (%2). It was left unchanged; "
                                                      "restore it from a backup.")
                                           .arg(dbPath, s.ok ? result.toString() : s.error));
    }

    const int latest = migrations.empty() ? 0 : migrations.back().version;
    if (version.toInt() > latest)
        return failure(E::TooNew, QStringLiteral("This library was made by a newer Visualis (schema %1; this version "
                                                 "knows up to %2). It was left unchanged.")
                                      .arg(version.toInt()).arg(latest));

    // WAL lets the UI read while a write commits; FULL sync makes each commit survive power loss.
    QVariant mode;
    exec(db, "PRAGMA journal_mode = WAL", &mode);
    if (mode.toString().toLower() != "wal")
        return failure(E::CannotCreate, QStringLiteral("%1 can't use write-ahead logging (got '%2').")
                                            .arg(dbPath, mode.toString()));
    exec(db, "PRAGMA synchronous = FULL");
    exec(db, "PRAGMA foreign_keys = ON");
    if (empty)
        exec(db, QStringLiteral("PRAGMA application_id = %1").arg(kApplicationId));

    if (version.toInt() == latest)
        return {};

    if (!empty) {
        // A full copy before changing the schema, so a bad migration can always be undone.
        QString backup = dbPath + QStringLiteral(".before-v%1").arg(latest);
        for (int n = 2; QFile::exists(backup); ++n)
            backup = dbPath + QStringLiteral(".before-v%1-%2").arg(latest).arg(n);
        QSqlQuery q(db);
        q.prepare("VACUUM INTO ?");
        q.addBindValue(backup);
        if (!q.exec())
            return failure(E::CannotCreate, QStringLiteral("Couldn't save a copy before updating the library: %1. "
                                                           "The library was left unchanged.").arg(q.lastError().text()));
    }

    for (const Migration &m : migrations) {
        if (m.version <= version.toInt())
            continue;
        if (!db.transaction())
            return failure(E::MigrationFailed, db.lastError().text());
        Step s;
        for (const QString &sql : m.statements) {
            if (s = exec(db, sql); !s.ok)
                break;
        }
        if (s.ok)
            s = exec(db, QStringLiteral("PRAGMA user_version = %1").arg(m.version));
        if (!s.ok || !db.commit()) {
            const QString why = s.ok ? db.lastError().text() : s.error;
            db.rollback();
            QVariant now;
            exec(db, "PRAGMA user_version", &now);
            return failure(E::MigrationFailed, QStringLiteral("Updating the library to schema %1 failed: %2. "
                                                              "It was rolled back and is still at schema %3.")
                                                   .arg(m.version).arg(why).arg(now.toInt()));
        }
    }
    return {};
}

} // namespace

QString Library::migrationOrderError(const std::vector<Migration> &migrations)
{
    if (migrations.empty())
        return QStringLiteral("there are none");
    for (std::size_t i = 0; i < migrations.size(); ++i) {
        const int expected = int(i) + 1;
        if (migrations[i].version != expected)
            return QStringLiteral("step %1 is version %2, expected %3").arg(i + 1).arg(migrations[i].version).arg(expected);
    }
    return {};
}

const std::vector<Migration> &Library::migrations()
{
    // Append only. Never edit a step that has shipped: libraries in the field already ran it.
    static const std::vector<Migration> all = {
        {1, {"CREATE TABLE setting (key TEXT PRIMARY KEY, value TEXT NOT NULL) WITHOUT ROWID"}},
        // Songs (plan 5.2). Deleting a song removes its groups and arrangements; deleting a group
        // removes it from every arrangement, as in ProPresenter.
        {2, {"CREATE TABLE song ("
             " id TEXT PRIMARY KEY, title TEXT NOT NULL,"
             " ccli_number TEXT NOT NULL DEFAULT '', authors TEXT NOT NULL DEFAULT '',"
             " copyright TEXT NOT NULL DEFAULT '', pco_song_id TEXT NOT NULL DEFAULT '',"
             " default_arrangement TEXT REFERENCES arrangement(id) ON DELETE SET NULL DEFERRABLE INITIALLY DEFERRED,"
             " created_at TEXT NOT NULL, updated_at TEXT NOT NULL)",
             "CREATE INDEX song_title ON song(title COLLATE NOCASE)",
             "CREATE TABLE song_group ("
             " id TEXT PRIMARY KEY, song_id TEXT NOT NULL REFERENCES song(id) ON DELETE CASCADE,"
             " position INTEGER NOT NULL, label TEXT NOT NULL, color TEXT NOT NULL,"
             " slides TEXT NOT NULL)",   // JSON array of slide texts
             "CREATE INDEX song_group_song ON song_group(song_id, position)",
             "CREATE TABLE arrangement ("
             " id TEXT PRIMARY KEY, song_id TEXT NOT NULL REFERENCES song(id) ON DELETE CASCADE,"
             " position INTEGER NOT NULL, name TEXT NOT NULL, pco_arrangement_id TEXT NOT NULL DEFAULT '')",
             "CREATE INDEX arrangement_song ON arrangement(song_id, position)",
             "CREATE TABLE arrangement_step ("
             " arrangement_id TEXT NOT NULL REFERENCES arrangement(id) ON DELETE CASCADE,"
             " position INTEGER NOT NULL,"
             " group_id TEXT NOT NULL REFERENCES song_group(id) ON DELETE CASCADE,"
             " PRIMARY KEY (arrangement_id, position)) WITHOUT ROWID",
             "CREATE INDEX arrangement_step_group ON arrangement_step(group_id)"}},
        // Services (plan 5.2, #50). An item refers to what it shows by id (`ref_id`), not by a
        // foreign key, because it may be a song, media, or a presentation; a song item whose
        // song is gone loads as a placeholder (ServiceStore).
        {3, {"CREATE TABLE service ("
             " id TEXT PRIMARY KEY, title TEXT NOT NULL, date TEXT NOT NULL DEFAULT '',"
             " pco_plan_id TEXT NOT NULL DEFAULT '', pco_service_type_id TEXT NOT NULL DEFAULT '',"
             " last_imported_at TEXT NOT NULL DEFAULT '',"
             " created_at TEXT NOT NULL, updated_at TEXT NOT NULL)",
             "CREATE INDEX service_date ON service(date)",
             "CREATE TABLE service_item ("
             " id TEXT PRIMARY KEY, service_id TEXT NOT NULL REFERENCES service(id) ON DELETE CASCADE,"
             " position INTEGER NOT NULL, kind TEXT NOT NULL, title TEXT NOT NULL DEFAULT '',"
             " ref_id TEXT NOT NULL DEFAULT '', arrangement_id TEXT NOT NULL DEFAULT '',"
             " custom_sequence TEXT NOT NULL DEFAULT '[]',"   // JSON array of group labels
             " body TEXT NOT NULL DEFAULT '', service_position TEXT NOT NULL DEFAULT '',"
             " pco_item_id TEXT NOT NULL DEFAULT '',"
             " overrides TEXT NOT NULL DEFAULT '{}', import_snapshot TEXT NOT NULL DEFAULT '{}')",
             "CREATE INDEX service_item_service ON service_item(service_id, position)",
             "CREATE INDEX service_item_pco ON service_item(pco_item_id)"}},
        // The plan's link back to Planning Center, for "Open in Planning Center" (#54).
        {4, {"ALTER TABLE service ADD COLUMN pco_plan_url TEXT NOT NULL DEFAULT ''"}},
        // Templates (plan 5.4, #92). The body is the template's JSON (templatejson.h); name and
        // kind are copied out for listing. Built-in templates live in code, not here. A song's
        // default template is a plain id, not a foreign key: one that's gone falls back to the
        // built-in for its kind. Slide overrides are a JSON array parallel to the group's slides.
        {5, {"CREATE TABLE template ("
             " id TEXT PRIMARY KEY, name TEXT NOT NULL, kind TEXT NOT NULL, body TEXT NOT NULL,"
             " created_at TEXT NOT NULL, updated_at TEXT NOT NULL)",
             "CREATE INDEX template_name ON template(name COLLATE NOCASE)",
             "ALTER TABLE song ADD COLUMN default_template TEXT NOT NULL DEFAULT ''",
             "ALTER TABLE song_group ADD COLUMN slide_overrides TEXT NOT NULL DEFAULT '[]'"}},
        // Re-import (#56): items Planning Center took out stay, flagged, until the operator
        // removes them; imported items the operator deleted are remembered, so they stay deleted.
        {6, {"ALTER TABLE service_item ADD COLUMN pco_removed INTEGER NOT NULL DEFAULT 0",
             "CREATE TABLE service_removed_pco_item ("
             " service_id TEXT NOT NULL REFERENCES service(id) ON DELETE CASCADE,"
             " pco_item_id TEXT NOT NULL, import_snapshot TEXT NOT NULL DEFAULT '{}',"
             " PRIMARY KEY (service_id, pco_item_id))"}},
        // The media library (plan 5.9, #97). Files live in media/ under their SHA-256; the row
        // holds what probing found.
        {7, {"CREATE TABLE media_asset ("
             " id TEXT PRIMARY KEY, content_hash TEXT NOT NULL UNIQUE, file TEXT NOT NULL,"
             " original_name TEXT NOT NULL DEFAULT '', kind TEXT NOT NULL,"
             " width INTEGER NOT NULL DEFAULT 0, height INTEGER NOT NULL DEFAULT 0,"
             " duration_ms INTEGER NOT NULL DEFAULT 0, frame_rate REAL NOT NULL DEFAULT 0,"
             " codec TEXT NOT NULL DEFAULT '', created_at TEXT NOT NULL)"}},
        // Default backgrounds (#99): a song's, a group's, and a service's media asset. Plain ids,
        // like default_template: an asset that's gone is an alert when it would show.
        {8, {"ALTER TABLE song ADD COLUMN default_background TEXT NOT NULL DEFAULT ''",
             "ALTER TABLE song_group ADD COLUMN default_background TEXT NOT NULL DEFAULT ''",
             "ALTER TABLE service ADD COLUMN default_background TEXT NOT NULL DEFAULT ''"}},
        // The translation registry and its licensing record (Phase 4 spec section 2, #203).
        // TranslationStore checks `source` and `license_basis` against the known values; the
        // table only refuses an empty basis, so a new value needs no table rebuild. API keys
        // are never stored here: they're in the Keychain.
        {9, {"CREATE TABLE bible_translation ("
             " id TEXT PRIMARY KEY, abbrev TEXT NOT NULL, name TEXT NOT NULL,"
             " source TEXT NOT NULL, source_config TEXT NOT NULL DEFAULT '{}',"
             " license_basis TEXT NOT NULL CHECK (license_basis <> ''),"
             " attribution_short TEXT NOT NULL, attribution_full TEXT NOT NULL DEFAULT '',"
             " enabled INTEGER NOT NULL DEFAULT 1)",
             "CREATE UNIQUE INDEX bible_translation_abbrev ON bible_translation(abbrev COLLATE NOCASE)"}},
        // A reading's translations, layout, pasted text and moved slide breaks (Phase 4 spec
        // section 6, #206), as JSON: scripture/itempassage.h has the keys.
        {10, {"ALTER TABLE service_item ADD COLUMN passage TEXT NOT NULL DEFAULT '{}'"}},
        // The other song details ProPresenter keeps (#403). Year is stored as text, as typed.
        // Artwork is a media asset id, like default_background.
        {11, {"ALTER TABLE song ADD COLUMN artist TEXT NOT NULL DEFAULT ''",
              "ALTER TABLE song ADD COLUMN album TEXT NOT NULL DEFAULT ''",
              "ALTER TABLE song ADD COLUMN publisher TEXT NOT NULL DEFAULT ''",
              "ALTER TABLE song ADD COLUMN year TEXT NOT NULL DEFAULT ''",
              "ALTER TABLE song ADD COLUMN artwork TEXT NOT NULL DEFAULT ''"}},
        // A header's color (#412) is "#RRGGBB", or empty for none.
        {12, {"ALTER TABLE service_item ADD COLUMN color TEXT NOT NULL DEFAULT ''"}},
        // Presentations (plan 5.2, 5.7, #345) store a deck as rendered slides. Each slide is a
        // PNG in media/, named by its hash. The sweep (#114) keeps every hash listed here. A
        // service item refers to a presentation by ref_id, the same way it refers to a song.
        {13, {"CREATE TABLE presentation ("
              " id TEXT PRIMARY KEY, title TEXT NOT NULL, source_path TEXT NOT NULL DEFAULT '',"
              " created_at TEXT NOT NULL, updated_at TEXT NOT NULL)",
              "CREATE TABLE presentation_slide ("
              " presentation_id TEXT NOT NULL REFERENCES presentation(id) ON DELETE CASCADE,"
              " position INTEGER NOT NULL, content_hash TEXT NOT NULL, file TEXT NOT NULL,"
              " width INTEGER NOT NULL DEFAULT 0, height INTEGER NOT NULL DEFAULT 0,"
              " PRIMARY KEY (presentation_id, position)) WITHOUT ROWID",
              "CREATE INDEX presentation_slide_file ON presentation_slide(file)"}},
        // Each slide's speaker notes (#346), read from the deck for the stage display.
        {14, {"ALTER TABLE presentation_slide ADD COLUMN notes TEXT NOT NULL DEFAULT ''"}},
        // The deck's size and modified time when it was converted (#347), so a change to the
        // file shows. A deck imported before #347 has -1 and '', meaning not known.
        {15, {"ALTER TABLE presentation ADD COLUMN source_size INTEGER NOT NULL DEFAULT -1",
              "ALTER TABLE presentation ADD COLUMN source_modified TEXT NOT NULL DEFAULT ''"}},
        // The video background's end action, 'loop' or 'hold' (#495). Every video imported before
        // this column existed loops. The column has no CHECK constraint, so #574 added 'next'
        // without rebuilding the table.
        {16, {"ALTER TABLE media_asset ADD COLUMN end_action TEXT NOT NULL DEFAULT 'loop'"}},
        // Which songs were shown (#378), with one entry per song, service and usage day. A usage day
        // runs from 4:00 to 4:00 (see usageDay). The table has no foreign keys and keeps the title and
        // credits as they were, so an entry remains after its song or service is deleted. service_id is
        // '' for a song shown outside a service. last_shown_at is when the song last came up that day.
        {17, {"CREATE TABLE song_usage ("
              " id TEXT PRIMARY KEY, shown_at TEXT NOT NULL, last_shown_at TEXT NOT NULL,"
              " day TEXT NOT NULL,"
              " service_id TEXT NOT NULL DEFAULT '', song_id TEXT NOT NULL, title TEXT NOT NULL,"
              " authors TEXT NOT NULL DEFAULT '', ccli_number TEXT NOT NULL DEFAULT '',"
              " UNIQUE (day, service_id, song_id))"}},
        // Each image's or video's scaling, 'default', 'fill' or 'fit' (#420). Media imported before
        // this column existed is on the default. Like end_action, it has no CHECK constraint.
        {18, {"ALTER TABLE media_asset ADD COLUMN scaling TEXT NOT NULL DEFAULT 'default'"}},
        // How long each still stays up before the next file in its media playlist, in milliseconds
        // (#574). 0 means it stays until something replaces it. Every still imported before this column
        // existed has 0.
        {19, {"ALTER TABLE media_asset ADD COLUMN still_ms INTEGER NOT NULL DEFAULT 0"}},
    };
    return all;
}

int Library::latestVersion()
{
    return migrations().back().version;
}

Library::OpenResult Library::open(const QString &folder)
{
    return open(folder, migrations());
}

Library::OpenResult Library::open(const QString &folder, const std::vector<Migration> &migrations)
{
    // A bug in Visualis, not in the library: refuse before creating or touching anything.
    if (const QString bad = migrationOrderError(migrations); !bad.isEmpty()) {
        qCCritical(lcLibrary).noquote() << "schema migrations out of order:" << bad;
        return failure(OpenError::MigrationFailed,
                       QStringLiteral("This version of Visualis can't update libraries safely (its schema steps are "
                                      "out of order: %1). The library was left unchanged.").arg(bad));
    }
    const QFileInfo info(folder);
    if (info.exists() && !info.isDir())
        return failure(OpenError::NotADirectory, QStringLiteral("%1 is a file, not a library folder.").arg(folder));
    const QString root = info.absoluteFilePath();
    const auto cannotCreate = [&] {
        return failure(OpenError::CannotCreate, QStringLiteral("Can't create the library folder %1.").arg(root));
    };
    if (!QDir().mkpath(root))
        return cannotCreate();
    // Before anything else in the folder is touched: one Visualis process per library (#109).
    OpenResult refused;
    std::unique_ptr<QLockFile> lock = lockFolder(root, refused);
    if (!lock)
        return refused;
    if (!QDir(root).mkpath(kMediaFolder))
        return cannotCreate();

    const QString dbPath = QDir(root).filePath(kDatabaseFile);
    const bool existed = QFileInfo(dbPath).size() > 0;
    if (existed && !isSqliteFile(dbPath))
        return failure(OpenError::Corrupt, QStringLiteral("%1 isn't a database file. It was left unchanged; "
                                                          "restore it from a backup.").arg(dbPath));

    const QString connection = "visualis-library-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connection);
        db.setDatabaseName(dbPath);
        // A write waits this long for another connection's transaction (an import on a
        // worker thread, #69) instead of failing at once.
        db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=%1").arg(kBusyTimeoutMs));
    }
    OpenResult r = prepare(connection, dbPath, existed, migrations);
    if (r.error != OpenError::None) {
        QSqlDatabase::database(connection, false).close();
        QSqlDatabase::removeDatabase(connection);
        return r;
    }
    r.library.reset(new Library(root, connection, std::move(lock)));
    return r;
}

Library::Library(const QString &folder, const QString &connectionName, std::unique_ptr<QLockFile> lock)
    : m_folder(folder)
    , m_connectionName(connectionName)
    , m_lock(std::move(lock))
{
}

Library::~Library()
{
    {
        // Fold the write-ahead log back into library.sqlite, so a closed library is one
        // complete file that can be copied or synced on its own. Best-effort: the WAL is
        // durable without it. So it never waits on another program holding the database;
        // closing runs on the GUI thread, and waiting froze it for the 5 s timeout (#90).
        QSqlDatabase db = database();
        exec(db, "PRAGMA busy_timeout = 0");
        QSqlQuery q(db);
        // One row: busy, frames in the log, frames checkpointed.
        if (!q.exec("PRAGMA wal_checkpoint(TRUNCATE)"))
            qCInfo(lcLibrary).noquote() << "closed without a checkpoint:" << q.lastError().text();
        else if (q.next() && q.value(0).toInt() != 0)
            qCInfo(lcLibrary) << "closed without a full checkpoint: another connection is using the library";
    }
    QSqlDatabase::database(m_connectionName, false).close();
    QSqlDatabase::removeDatabase(m_connectionName);
}

std::unique_ptr<QLockFile> Library::lock(const QString &folder, QString *why)
{
    OpenResult refused;
    std::unique_ptr<QLockFile> held = lockFolder(folder, refused);
    if (!held && why)
        *why = refused.message;
    return held;
}

QString Library::databasePath() const
{
    return databasePath(m_folder);
}

QString Library::mediaPath() const
{
    return mediaPath(m_folder);
}

QString Library::databasePath(const QString &folder)
{
    return QDir(folder).filePath(kDatabaseFile);
}

QString Library::mediaPath(const QString &folder)
{
    return QDir(folder).filePath(kMediaFolder);
}

QSqlDatabase Library::database() const
{
    return QSqlDatabase::database(m_connectionName, false);
}

int Library::schemaVersion() const
{
    QSqlDatabase db = database();
    QVariant v;
    exec(db, "PRAGMA user_version", &v);
    return v.toInt();
}

std::optional<Library::ChangeCount> Library::changeCount() const
{
    QSqlDatabase db = database();
    QVariant here, elsewhere;
    if (!exec(db, "SELECT total_changes()", &here).ok || !exec(db, "PRAGMA data_version", &elsewhere).ok
        || !here.isValid() || !elsewhere.isValid())
        return std::nullopt;
    return ChangeCount{here.toLongLong(), elsewhere.toLongLong()};
}

QString Library::setting(const QString &key, const QString &fallback) const
{
    QSqlQuery q(database());
    q.prepare("SELECT value FROM setting WHERE key = ?");
    q.addBindValue(key);
    return q.exec() && q.next() ? q.value(0).toString() : fallback;
}

bool Library::isBusy(const QSqlError &error)
{
    // The low byte of an extended code is the primary code, so this also matches SQLITE_BUSY_RECOVERY.
    return (error.nativeErrorCode().toInt() & 0xff) == 5;   // SQLITE_BUSY
}

static Library::SettingRead failedRead(const QSqlError &error)
{
    return {{}, error.text(), Library::isBusy(error)};
}

static Library::SettingRead readSettingFrom(QSqlDatabase db, const QString &key, bool wait)
{
    QSqlQuery q(db);
    // prepare() fails, not exec(), when the table can't be read.
    if (!q.prepare("SELECT value FROM setting WHERE key = ?"))
        return failedRead(q.lastError());
    q.addBindValue(key);
    if (wait) {
        if (!q.exec())
            return failedRead(q.lastError());
    } else if (const Library::WriteNow read = Library::writeNow(db, q); !read.ok()) {
        return {{}, read.error, read.busy()};
    }
    if (q.next())
        return {q.value(0).toString(), {}};
    return q.lastError().isValid() ? failedRead(q.lastError()) : Library::SettingRead{};
}

Library::SettingRead Library::readSetting(const QString &key) const
{
    return readSettingFrom(database(), key, true);
}

Library::SettingRead Library::readSettingNow(const QString &key) const
{
    return readSettingFrom(database(), key, false);
}

Library::WriteNow Library::setSetting(const QString &key, const QString &value)
{
    QSqlDatabase db = database();
    QSqlQuery q(db);
    q.prepare("INSERT INTO setting (key, value) VALUES (?, ?) "
              "ON CONFLICT(key) DO UPDATE SET value = excluded.value");
    q.addBindValue(key);
    q.addBindValue(value.isNull() ? QStringLiteral("") : value);   // Qt binds a null QString as NULL
    const WriteNow w = writeNow(db, q);
    if (!w.ok())
        qCWarning(lcLibrary).noquote() << "couldn't save setting" << key << ":" << w.error;
    return w;
}

Library::WriteNow Library::copySetting(const QString &from, const QString &to)
{
    QSqlDatabase db = database();
    QSqlQuery q(db);
    q.prepare("INSERT INTO setting (key, value) SELECT ?, value FROM setting WHERE key = ?");
    q.addBindValue(to);
    q.addBindValue(from);
    WriteNow w = writeNow(db, q);
    if (w.ok() && w.rowsAffected == 0)
        w = {WriteNow::Outcome::Failed, QStringLiteral("there's no such setting")};
    if (!w.ok())
        qCWarning(lcLibrary).noquote() << "couldn't copy setting" << from << "to" << to << ":" << w.error;
    return w;
}

Library::WriteNow Library::writeNow(QSqlDatabase db, QSqlQuery &query)
{
    QSqlQuery pragma(db);
    pragma.exec(QStringLiteral("PRAGMA busy_timeout = 0"));
    WriteNow r;
    const bool done = query.exec();
    const QSqlError error = query.lastError();
    r.rowsAffected = query.numRowsAffected();
    pragma.exec(QStringLiteral("PRAGMA busy_timeout = %1").arg(kBusyTimeoutMs));
    if (done)
        return r;
    r.error = error.text();
    if (isBusy(error))
        r.outcome = WriteNow::Outcome::Busy;
    else if (error.nativeErrorCode() == QLatin1String("2067"))   // SQLITE_CONSTRAINT_UNIQUE
        r.outcome = WriteNow::Outcome::UniqueViolation;
    else
        r.outcome = WriteNow::Outcome::Failed;
    return r;
}

Library::ReadNow::ReadNow(const Library &library)
    : m_db(library.database())
{
    QSqlQuery q(m_db);
    q.exec(QStringLiteral("PRAGMA busy_timeout = 0"));
    m_began = q.exec(QStringLiteral("BEGIN"));
}

Library::ReadNow::~ReadNow()
{
    QSqlQuery q(m_db);
    if (m_began)
        q.exec(QStringLiteral("COMMIT"));
    q.exec(QStringLiteral("PRAGMA busy_timeout = %1").arg(kBusyTimeoutMs));
}

Library::Transaction::Transaction(Library &library, Lock lock)
    : m_db(library.database())
{
    if (lock == Lock::Wait) {
        m_open = m_db.transaction();
        if (!m_open)
            m_error = m_db.lastError().text();
        return;
    }
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("BEGIN IMMEDIATE"));
    const WriteNow begun = writeNow(m_db, q);
    m_open = begun.ok();
    m_busy = begun.busy();
    if (!m_open)
        m_error = m_busy ? QStringLiteral("The library is in use by another program.") : begun.error;
}

Library::Transaction::~Transaction()
{
    if (m_open)
        m_db.rollback();
}

QString Library::Transaction::commit()
{
    if (!m_open)
        return m_error.isEmpty() ? QStringLiteral("no transaction") : m_error;
    m_open = false;
    if (m_db.commit())
        return {};
    const QString error = m_db.lastError().text();
    m_db.rollback();
    return error;
}

} // namespace visualis
