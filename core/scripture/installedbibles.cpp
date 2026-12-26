#include "scripture/installedbibles.h"

#include "library/library.h"
#include "library/libraryfiles.h"
#include "media/mediafiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>

#include <filesystem>
#include <optional>

namespace visualis {

namespace {

constexpr int kVersion = 1;   // the file's user_version
constexpr int kMaxAbbreviation = 12;
constexpr int kMaxName = 100;
constexpr int kMaxAttribution = 300;   // it shows on every slide

std::filesystem::path native(const QString &path)
{
    return QFileInfo(path).filesystemFilePath();
}

QString renameOver(const QString &from, const QString &to)
{
    std::error_code error;
    std::filesystem::rename(native(from), native(to), error);
    return error ? QString::fromStdString(error.message()) : QString();
}

// A second name for the file at `path`, or a copy where the disk's format has no hard links.
QString keepAs(const QString &path, const QString &kept)
{
    QFile::remove(kept);
    std::error_code error;
    std::filesystem::create_hard_link(native(path), native(kept), error);
    if (error)
        std::filesystem::copy_file(native(path), native(kept), error);
    return error ? QString::fromStdString(error.message()) : QString();
}

// Whether SQLite said that the file isn't a database (SQLITE_NOTADB) or is damaged (SQLITE_CORRUPT).
bool saysDamaged(const QSqlError &error)
{
    const int code = error.nativeErrorCode().toInt() & 0xff;
    return code == 26 || code == 11;
}

std::optional<BibleTranslation> find(const QList<BibleTranslation> &all, const QString &abbrev)
{
    for (const BibleTranslation &t : all)
        if (t.abbrev.compare(abbrev, Qt::CaseInsensitive) == 0)
            return t;
    return std::nullopt;
}

// The registry's row for `t`, which replaces `old` when there is one.
BibleTranslation rowFor(const BundledTranslation &t, const std::optional<BibleTranslation> &old)
{
    BibleTranslation row = old.value_or(BibleTranslation{});
    row.abbrev = t.abbrev;
    row.name = t.name;
    row.source = QStringLiteral("installed");
    row.sourceConfig = QString::fromUtf8(QJsonDocument(QJsonObject{{"file", t.source}}).toJson(QJsonDocument::Compact));
    row.licenseBasis = t.licenseBasis;
    row.attributionShort = t.attributionShort;
    row.attributionFull = t.attributionFull;
    return row;
}

} // namespace

QString installedBiblesPath(const QString &libraryFolder)
{
    return QDir(libraryFolder).filePath(QStringLiteral("installed-bibles.sqlite"));
}

InstalledBibles readInstalledBibles(const QString &path)
{
    if (!QFileInfo(path).isFile())
        return {};
    int version = 0;
    const QString error = withConnection(path, QStringLiteral("QSQLITE_OPEN_READONLY"), [&](QSqlDatabase &db) {
        QSqlQuery q(db);
        if (!q.exec(QStringLiteral("PRAGMA user_version")) || !q.next())
            return q.lastError().text() + QLatin1Char(' ');   // never empty
        version = q.value(0).toInt();
        return QString();
    });
    if (error.isEmpty() && version > kVersion)
        return {InstalledBibles::State::TooNew, {}};
    const BundledSource source(path);
    if (!error.isEmpty() || !source.openError().isEmpty())
        return {InstalledBibles::State::Damaged, {}};
    return {InstalledBibles::State::Ok, source.translations()};
}

QString installProblem(const QList<BibleTranslation> &registered, const BundledTranslation &t)
{
    static const QRegularExpression abbreviation(QStringLiteral("^[\\p{L}\\p{N}][\\p{L}\\p{N}-]*$"));
    if (t.abbrev.trimmed().isEmpty())
        return QStringLiteral("Give the translation an abbreviation.");
    if (t.abbrev.size() > kMaxAbbreviation)
        return QStringLiteral("The abbreviation can have at most %1 characters.").arg(kMaxAbbreviation);
    if (!abbreviation.match(t.abbrev).hasMatch())
        return QStringLiteral("The abbreviation can have only letters, numbers and hyphens.");
    if (const auto taken = find(registered, t.abbrev); taken && taken->bundled())
        return QStringLiteral("%1 comes with Visualis. Choose another abbreviation.").arg(taken->abbrev);
    else if (taken && !taken->installed())
        return QStringLiteral("The library already has another translation called %1. Choose another abbreviation.")
            .arg(taken->abbrev);
    if (t.name.trimmed().isEmpty())
        return QStringLiteral("Give the translation a name.");
    if (t.name.size() > kMaxName)
        return QStringLiteral("The name can have at most %1 characters.").arg(kMaxName);
    if (t.licenseBasis != QLatin1String("public_domain") && t.licenseBasis != QLatin1String("open_license"))
        return QStringLiteral("Choose why the church may use it.");
    if (t.licenseBasis == QLatin1String("open_license") && t.attributionFull.trimmed().isEmpty())
        return QStringLiteral("An open license needs the attribution shown on the slides.");
    if (t.attributionFull.size() > kMaxAttribution)
        return QStringLiteral("The attribution can have at most %1 characters.").arg(kMaxAttribution);
    return {};
}

StagedBibles::StagedBibles(const QString &path, Change change, const BundledTranslation &translation)
    : m_path(path), m_change(change), m_translation(translation)
{
}

StagedBibles::~StagedBibles()
{
    if (!m_staged.isEmpty())
        QFile::remove(m_staged);
}

std::unique_ptr<StagedBibles> StagedBibles::withTranslation(const QString &path, const BundledTranslation &translation,
                                                            const UsfxImport &text, const std::atomic_bool *stop)
{
    std::unique_ptr<StagedBibles> staged(new StagedBibles(path, Change::Install, translation));
    staged->write(&text, stop);
    return staged;
}

std::unique_ptr<StagedBibles> StagedBibles::without(const QString &path, const QString &abbrev, const std::atomic_bool *stop)
{
    std::unique_ptr<StagedBibles> staged(new StagedBibles(path, Change::Remove, {.abbrev = abbrev}));
    staged->write(nullptr, stop);
    return staged;
}

void StagedBibles::write(const UsfxImport *text, const std::atomic_bool *stop)
{
    const auto stopped = [stop] { return stop && *stop; };
    const auto failed = [this](const QString &why) {
        m_error = QStringLiteral("The installed Bibles couldn't be written: %1.").arg(why);
    };
    const InstalledBibles::State state = readInstalledBibles(m_path).state;
    if (state == InstalledBibles::State::TooNew) {
        m_error = QStringLiteral("A newer Visualis installed this library's translations. Use that version to change them.");
        return;
    }
    m_oldIsDamaged = state == InstalledBibles::State::Damaged;
    bool copyOld = QFileInfo(m_path).isFile() && !m_oldIsDamaged;
    if (!text && !copyOld)
        return;   // no text to remove: only the row goes

    m_staged = m_path + QStringLiteral(".partial");
    const auto discard = [this] {
        // A journal left by a crash would be applied to the new file.
        QFile::remove(m_staged);
        QFile::remove(m_staged + QStringLiteral("-journal"));
    };
    discard();
    if (copyOld && !stopped()) {
        bool damaged = false;
        const QString error = withConnection(m_path, QStringLiteral("QSQLITE_OPEN_READONLY"), [&](QSqlDatabase &db) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("VACUUM INTO ?"));
            q.addBindValue(m_staged);
            if (q.exec())
                return QString();
            damaged = saysDamaged(q.lastError());
            return q.lastError().text();
        });
        if (damaged) {   // past its first pages: start a new file, as for one that doesn't open
            m_oldIsDamaged = true;
            copyOld = false;
            discard();
            if (!text) {
                m_staged.clear();
                return;
            }
        } else if (!error.isEmpty()) {
            return failed(error);
        }
    }
    const QString error = withConnection(m_staged, {}, [&](QSqlDatabase &db) {
        QSqlQuery q(db);
        // The file is thrown away if anything goes wrong, so it needs no journal, and one sync at the end.
        q.exec(QStringLiteral("PRAGMA journal_mode = OFF"));
        q.finish();
        q.exec(QStringLiteral("PRAGMA synchronous = OFF"));
        const QString written = text ? writeBundledTranslation(db, m_translation, *text, stop)
                                     : removeBundledTranslation(db, m_translation.abbrev);
        if (!written.isEmpty())
            return written;
        return q.exec(QStringLiteral("PRAGMA user_version = %1").arg(kVersion)) ? QString() : q.lastError().text();
    });
    if (stopped())
        return failed(QStringLiteral("stopped"));
    if (!error.isEmpty())
        return failed(error);
    if (QFile f(m_staged); !f.open(QIODevice::ReadWrite) || !syncToDisk(f))
        return failed(f.errorString());
}

TranslationStore::Result StagedBibles::changeRow(Library &library) const
{
    TranslationStore store(library);
    const QList<BibleTranslation> all = store.list();
    const std::optional<BibleTranslation> old = find(all, m_translation.abbrev);
    if (m_change == Change::Install) {
        if (const QString problem = installProblem(all, m_translation); !problem.isEmpty())
            return {false, problem};
        BibleTranslation row = rowFor(m_translation, old);
        return store.save(row);
    }
    if (!old || !old->installed())
        return {false, QStringLiteral("%1 isn't an installed translation.").arg(m_translation.abbrev)};
    if (const TranslationStore::Result removed = store.remove(old->id); !removed.ok)
        return removed;
    // Or installing it again later would make it the default again without a word.
    const QString key = QString::fromLatin1(TranslationStore::kDefaultSetting);
    if (library.setting(key).compare(old->abbrev, Qt::CaseInsensitive) != 0)
        return {};
    const Library::WriteNow reset = library.setSetting(key, QString::fromLatin1(TranslationStore::kDefaultTranslation));
    return {reset.ok(), reset.error, reset.busy()};
}

TranslationStore::Result StagedBibles::commit(Library &library)
{
    if (!ok())
        return {false, m_error};
    Library::Transaction tx(library, Library::Transaction::Lock::NowOrBusy);
    if (!tx.ok())
        return {false, tx.error(), tx.busy()};
    if (const TranslationStore::Result changed = changeRow(library); !changed.ok)
        return changed;
    const auto failed = [](const QString &why) {
        return TranslationStore::Result{false, QStringLiteral("The installed Bibles couldn't be changed: %1.").arg(why)};
    };
    if (m_staged.isEmpty()) {
        const QString error = tx.commit();
        return error.isEmpty() ? TranslationStore::Result{} : failed(error);
    }

    // The old file keeps a second name until the row is committed, so it can go back.
    const QString previous = m_path + QStringLiteral(".previous");
    const bool replaces = QFileInfo::exists(m_path);
    if (replaces) {
        if (const QString error = keepAs(m_path, previous); !error.isEmpty())
            return failed(error);
    }
    if (const QString error = renameOver(m_staged, m_path); !error.isEmpty()) {
        QFile::remove(previous);
        return failed(error);
    }
    m_staged.clear();
    if (const QString error = tx.commit(); !error.isEmpty()) {
        if (replaces)
            renameOver(previous, m_path);
        else
            QFile::remove(m_path);
        return failed(error);
    }
    if (replaces && m_oldIsDamaged)
        renameOver(previous, m_path + QStringLiteral(".damaged"));   // what can't be read isn't deleted
    else
        QFile::remove(previous);
    return {};
}

TranslationStore::Result refreshInstalled(Library &library, const QList<BundledTranslation> &installed)
{
    TranslationStore store(library);
    const QList<BibleTranslation> all = store.list();
    for (const BundledTranslation &t : installed) {
        const std::optional<BibleTranslation> old = find(all, t.abbrev);
        if (!old || !old->installed())
            continue;
        BibleTranslation row = rowFor(t, old);
        if (row == *old)
            continue;
        if (const TranslationStore::Result saved = store.save(row); !saved.ok)
            return saved;
    }
    return {};
}

} // namespace visualis
