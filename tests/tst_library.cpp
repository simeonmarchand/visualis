#include "library/library.h"

#include <QDateTime>
#include <QDir>
#include <QProcess>
#include <QElapsedTimer>
#include <QFile>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include "childprocess.h"
#include "otherprogram.h"
#include "unreadabletable.h"

using visualis::Library;
using visualis::Migration;
using E = Library::OpenError;

namespace {

QVariant pragma(const Library &lib, const char *name)
{
    QSqlQuery q(lib.database());
    q.exec(QStringLiteral("PRAGMA %1").arg(name));
    return q.next() ? q.value(0) : QVariant();
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// Writes a plain SQLite file that isn't a Visualis library.
void makeForeignDatabase(const QString &path)
{
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "foreign");
        db.setDatabaseName(path);
        QVERIFY(db.open());
        QSqlQuery(db).exec("CREATE TABLE photos (id INTEGER PRIMARY KEY, name TEXT)");
        db.close();
    }
    QSqlDatabase::removeDatabase("foreign");
}

// Every entry in `folder`, hidden ones too.
QStringList listing(const QString &folder)
{
    return QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
}

// This binary as a second Visualis process holding `folder`; true once it has it.
bool holdLibrary(QProcess &process, const QString &folder)
{
    return childprocess::start(process, {"--hold-library", folder}, "locked").has_value();
}

// The child side of holdLibrary(): opens the library in argv[2] and keeps it.
int holdLibraryChild(char **argv)
{
    auto r = Library::open(QString::fromLocal8Bit(argv[2]));
    if (!r.library) {
        std::fprintf(stderr, "%s\n", qPrintable(r.message));
        return 1;
    }
    return childprocess::readyUntilParentGoes("locked");
}

const std::vector<Migration> v1 = {{1, {"CREATE TABLE note (id INTEGER PRIMARY KEY, text TEXT NOT NULL)"}}};
const std::vector<Migration> v1v2 = {v1[0], {2, {"ALTER TABLE note ADD COLUMN pinned INTEGER NOT NULL DEFAULT 0"}}};

} // namespace

class LibraryTest : public QObject
{
    Q_OBJECT

private slots:
    void createsANewLibrary()
    {
        QTemporaryDir tmp;
        const QString folder = tmp.filePath("Church Library");   // doesn't exist yet
        auto r = Library::open(folder);
        QCOMPARE(r.error, E::None);
        QVERIFY(r.library);
        QVERIFY(QFileInfo(folder + "/library.sqlite").isFile());
        QVERIFY(QFileInfo(folder + "/media").isDir());
        QCOMPARE(r.library->schemaVersion(), Library::latestVersion());
        QCOMPARE(pragma(*r.library, "journal_mode").toString(), QStringLiteral("wal"));
        QCOMPARE(pragma(*r.library, "foreign_keys").toInt(), 1);
        QCOMPARE(pragma(*r.library, "synchronous").toInt(), 2);   // FULL
        QCOMPARE(pragma(*r.library, "application_id").toInt(), 0x5649534C);
    }

    void settingsPersistAcrossReopen()
    {
        QTemporaryDir tmp;
        {
            auto r = Library::open(tmp.path());
            QVERIFY(r.library->setSetting("church.name", "Grace Fellowship").ok());
            QVERIFY(r.library->setSetting("church.name", "Grace Church").ok());   // overwrite
            QCOMPARE(r.library->setting("missing", "fallback"), QStringLiteral("fallback"));
            QVERIFY(r.library->setSetting("empty", QString()).ok());   // a null QString is stored as ""
            QCOMPARE(r.library->setting("empty", "fallback"), QString(""));
        }
        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::None);
        QCOMPARE(r.library->setting("church.name"), QStringLiteral("Grace Church"));
    }

    void twoLibrariesOpenAtOnce()
    {
        QTemporaryDir a, b;
        auto ra = Library::open(a.path());
        auto rb = Library::open(b.path());
        ra.library->setSetting("k", "a");
        rb.library->setSetting("k", "b");
        QCOMPARE(ra.library->setting("k"), QStringLiteral("a"));
        QCOMPARE(rb.library->setting("k"), QStringLiteral("b"));
    }

    void migratesAnOlderLibraryAndKeepsACopy()
    {
        QTemporaryDir tmp;
        {
            auto r = Library::open(tmp.path(), v1);
            QSqlQuery(r.library->database()).exec("INSERT INTO note (text) VALUES ('keep me')");
        }
        auto r = Library::open(tmp.path(), v1v2);
        QCOMPARE(r.error, E::None);
        QCOMPARE(r.library->schemaVersion(), 2);
        QSqlQuery q(r.library->database());
        QVERIFY(q.exec("SELECT text, pinned FROM note"));
        QVERIFY(q.next());
        QCOMPARE(q.value(0).toString(), QStringLiteral("keep me"));
        QCOMPARE(q.value(1).toInt(), 0);
        QVERIFY(QFile::exists(tmp.filePath("library.sqlite.before-v2")));
    }

    void failedMigrationRollsBack()
    {
        QTemporaryDir tmp;
        {
            auto r = Library::open(tmp.path(), v1);
            QSqlQuery(r.library->database()).exec("INSERT INTO note (text) VALUES ('keep me')");
        }
        // Step 2 makes one good change, then fails: the good change must not survive.
        std::vector<Migration> broken = {v1[0], {2, {"CREATE TABLE half_done (x)", "THIS IS NOT SQL"}}};
        auto r = Library::open(tmp.path(), broken);
        QCOMPARE(r.error, E::MigrationFailed);
        QVERIFY(!r.library);
        QVERIFY2(r.message.contains("still at schema 1"), qPrintable(r.message));

        auto again = Library::open(tmp.path(), v1);
        QCOMPARE(again.error, E::None);
        QCOMPARE(again.library->schemaVersion(), 1);
        QSqlQuery q(again.library->database());
        QVERIFY(!q.exec("SELECT * FROM half_done"));
        QVERIFY(q.exec("SELECT text FROM note") && q.next());
        QCOMPARE(q.value(0).toString(), QStringLiteral("keep me"));
    }

    // At merge time a PR's migration must be main's highest version + 1: a library opened
    // between a v6 and a later v5 would skip v5 forever.
    void theSchemaHistoryRunsOneToNWithoutGaps()
    {
        QCOMPARE(Library::migrationOrderError(Library::migrations()), QString());
        QCOMPARE(Library::migrations().back().version, Library::latestVersion());
    }

    void refusesAMigrationListOutOfOrder_data()
    {
        QTest::addColumn<QList<int>>("versions");
        QTest::addColumn<QString>("error");
        QTest::newRow("gap") << QList<int>{1, 3} << "step 2 is version 3, expected 2";
        QTest::newRow("duplicate") << QList<int>{1, 2, 2} << "step 3 is version 2, expected 3";
        QTest::newRow("swapped") << QList<int>{2, 1} << "step 1 is version 2, expected 1";
        QTest::newRow("not from 1") << QList<int>{2} << "step 1 is version 2, expected 1";
        QTest::newRow("zero") << QList<int>{0, 1} << "step 1 is version 0, expected 1";
        QTest::newRow("negative") << QList<int>{-1} << "step 1 is version -1, expected 1";
        QTest::newRow("empty") << QList<int>{} << "there are none";
    }
    void refusesAMigrationListOutOfOrder()
    {
        QFETCH(QList<int>, versions);
        QFETCH(QString, error);
        std::vector<Migration> list;
        for (int v : versions)
            list.push_back({v, {QStringLiteral("CREATE TABLE t%1 (x)").arg(v)}});
        QCOMPARE(Library::migrationOrderError(list), error);

        QTemporaryDir tmp;
        { QVERIFY(Library::open(tmp.path(), v1).library); }
        QTest::ignoreMessage(QtCriticalMsg, qPrintable("schema migrations out of order: " + error));
        auto r = Library::open(tmp.path(), list);
        QCOMPARE(r.error, E::MigrationFailed);
        QVERIFY(!r.library);
        QVERIFY2(r.message.contains(error), qPrintable(r.message));
        auto again = Library::open(tmp.path(), v1);   // untouched: no step ran, no copy was made
        QCOMPARE(again.library->schemaVersion(), 1);
        QVERIFY(QDir(tmp.path()).entryList({"library.sqlite.before-*"}, QDir::Files).isEmpty());

        // A folder that doesn't exist yet isn't created, nor its media/.
        const QString fresh = tmp.filePath("new library");
        QTest::ignoreMessage(QtCriticalMsg, qPrintable("schema migrations out of order: " + error));
        QCOMPARE(Library::open(fresh, list).error, E::MigrationFailed);
        QVERIFY(!QFileInfo::exists(fresh));
    }

    void refusesANewerLibrary()
    {
        QTemporaryDir tmp;
        { Library::open(tmp.path(), v1v2); }
        auto r = Library::open(tmp.path(), v1);
        QCOMPARE(r.error, E::TooNew);
        auto again = Library::open(tmp.path(), v1v2);   // still usable by the newer version
        QCOMPARE(again.error, E::None);
    }

    void refusesAFileThatIsNotADatabase()
    {
        QTemporaryDir tmp;
        const QString db = tmp.filePath("library.sqlite");
        QFile f(db);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("These are not the bytes you're looking for.");
        f.close();
        const QByteArray before = readAll(db);

        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::Corrupt);
        QCOMPARE(readAll(db), before);   // left unchanged
        QVERIFY(!QFile::exists(db + "-wal"));
    }

    void refusesAnotherProgramsDatabase()
    {
        QTemporaryDir tmp;
        makeForeignDatabase(tmp.filePath("library.sqlite"));
        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::NotALibrary);
    }

    void detectsADamagedLibrary()
    {
        QTemporaryDir tmp;
        int rootPage = 0, pageSize = 0;
        {
            auto r = Library::open(tmp.path());
            QSqlDatabase db = r.library->database();
            db.transaction();
            for (int i = 0; i < 3000; ++i)
                r.library->setSetting(QStringLiteral("key-%1").arg(i), QString(60, QChar('x')));
            db.commit();
            // Find the settings table's own pages, so later tables can't move the target.
            QSqlQuery q(db);
            QVERIFY(q.exec("SELECT rootpage FROM sqlite_schema WHERE name = 'setting'") && q.next());
            rootPage = q.value(0).toInt();
            pageSize = pragma(*r.library, "page_size").toInt();
        }
        // Overwrite the table's whole root page. (Partial scribbles can land in a page's free
        // space and leave the data intact; SQLite is then right to call the file fine.)
        QVERIFY(rootPage > 1);
        QFile f(tmp.filePath("library.sqlite"));
        QVERIFY(f.open(QIODevice::ReadWrite));
        f.seek(qint64(rootPage - 1) * pageSize);
        f.write(QByteArray(pageSize, '\xA5'));
        f.close();

        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::Corrupt);
        QVERIFY2(r.message.contains("integrity"), qPrintable(r.message));
    }

    // #109: one Visualis process per library. A second open is refused and touches nothing.
    void aSecondOpenIsRefusedAndChangesNothing()
    {
        QTemporaryDir tmp;
        auto first = Library::open(tmp.path(), v1);
        QVERIFY(first.library);
        QVERIFY(QSqlQuery(first.library->database()).exec("INSERT INTO note (text) VALUES ('keep me')"));
        const QString db = tmp.filePath("library.sqlite");
        const QByteArray bytes = readAll(db);
        const QDateTime modified = QFileInfo(db).lastModified();
        const QStringList entries = listing(tmp.path());

        // A newer schema, so a second open that got through would copy and migrate it.
        auto second = Library::open(tmp.path(), v1v2);
        QCOMPARE(second.error, E::InUse);
        QVERIFY(!second.library);
        QCOMPARE(second.message, QStringLiteral("This library is open in another Visualis window."));

        QCOMPARE(readAll(db), bytes);
        QCOMPARE(QFileInfo(db).lastModified(), modified);
        QCOMPARE(listing(tmp.path()), entries);
        QCOMPARE(first.library->schemaVersion(), 1);
        QSqlQuery q(first.library->database());
        QVERIFY(q.exec("SELECT text FROM note") && q.next());
        QCOMPARE(q.value(0).toString(), QStringLiteral("keep me"));
    }

    void closingReleasesTheLibraryForTheNextOpen()
    {
        QTemporaryDir tmp;
        {
            auto first = Library::open(tmp.path(), v1);
            QVERIFY(first.library);
        }
        auto again = Library::open(tmp.path(), v1);
        QCOMPARE(again.error, E::None);
        QVERIFY(again.library);
    }

    // #109 with a real second process: one holding the library keeps this one out.
    void anotherVisualisProcessKeepsTheLibrary()
    {
        QTemporaryDir tmp;
        QProcess other;
        QVERIFY(holdLibrary(other, tmp.path()));
        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::InUse);
        QCOMPARE(r.message, QStringLiteral("This library is open in another Visualis window."));
    }

    // #109: a crash leaves the lock file behind. The next start takes it over, or crash
    // recovery (#25) couldn't open the library.
    void aCrashedProcessLockIsTakenOver()
    {
        QTemporaryDir tmp;
        QProcess crashed;
        QVERIFY(holdLibrary(crashed, tmp.path()));
        crashed.kill();   // SIGKILL: no destructors, no unlock
        QVERIFY(crashed.waitForFinished(5000));
        QVERIFY(QFile::exists(tmp.filePath("library.lock")));

        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::None);
        QVERIFY(r.library);
    }

    // A library in a folder synced between Macs: the operator is told which Mac has it.
    // QLockFile can't see another host's processes, so this lock is never taken over.
    void aLockFromAnotherMacNamesIt()
    {
        QTemporaryDir tmp;
        { QVERIFY(Library::open(tmp.path(), v1).library); }
        QFile lock(tmp.filePath("library.lock"));   // what QLockFile writes on that Mac
        QVERIFY(lock.open(QIODevice::WriteOnly));
        lock.write("4242\nVisualis\nsanctuary-mac.local\n"
                   "11111111-2222-3333-4444-555555555555\n66666666-7777-8888-9999-000000000000\n");
        lock.close();

        auto r = Library::open(tmp.path(), v1);
        QCOMPARE(r.error, E::InUse);
        QCOMPARE(r.message, QStringLiteral("This library is open in Visualis on sanctuary-mac.local. If that Mac isn't running "
                                         "Visualis, delete library.lock in the library folder."));
        QVERIFY(lock.exists());   // left for that Mac
    }

    void refusesAFileInPlaceOfTheFolder()
    {
        QTemporaryDir tmp;
        QFile f(tmp.filePath("not-a-folder"));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.close();
        QCOMPARE(Library::open(f.fileName()).error, E::NotADirectory);
    }

    void reportsAFolderThatCannotBeCreated()
    {
        QCOMPARE(Library::open("/System/visualis-test-library").error, E::CannotCreate);
    }

    void closedLibraryIsOneCompleteFile()
    {
        QTemporaryDir tmp;
        {
            auto r = Library::open(tmp.path());
            r.library->setSetting("church.name", "Grace Church");
        }
        // Copy only library.sqlite, as a sync tool might, and the data must be in it.
        const QString copy = tmp.filePath("copy");
        QVERIFY(QDir().mkpath(copy));
        QVERIFY(QFile::copy(tmp.filePath("library.sqlite"), copy + "/library.sqlite"));
        auto r = Library::open(copy);
        QCOMPARE(r.error, E::None);
        QCOMPARE(r.library->setting("church.name"), QStringLiteral("Grace Church"));
    }

    // #90: the checkpoint on close is best-effort, so it must never wait on another
    // program that holds the database (it used to wait out the 5 s busy timeout).
    void closingNeverWaitsOnAnotherConnection_data()
    {
        QTest::addColumn<bool>("write");
        QTest::newRow("write lock") << true;
        QTest::newRow("read transaction") << false;
    }

    void closingNeverWaitsOnAnotherConnection()
    {
        QFETCH(bool, write);
        QTemporaryDir tmp;
        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::None);
        r.library->setSetting("church.name", "Grace Church");
        {
            OtherProgram other(tmp.path());
            QVERIFY(write ? other.holdWriteLock() : other.holdReadLock());

            QElapsedTimer t;
            t.start();
            r.library.reset();
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());

            QVERIFY(other.releaseLock());
        }

        auto again = Library::open(tmp.path());
        QCOMPARE(again.error, E::None);
        QCOMPARE(again.library->setting("church.name"), QStringLiteral("Grace Church"));
    }

    // #111: the one place that runs a write without waiting on another program's lock.
    void writeNowReportsBusyAndRestoresTheTimeout()
    {
        QTemporaryDir tmp;
        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::None);
        QSqlDatabase db = r.library->database();
        {
            OtherProgram other(tmp.path());
            QVERIFY(other.holdWriteLock());

            QSqlQuery q(db);
            q.prepare("INSERT INTO setting (key, value) VALUES ('church.name', 'Grace Church')");
            QElapsedTimer t;
            t.start();
            const Library::WriteNow w = Library::writeNow(db, q);
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(w.outcome, Library::WriteNow::Outcome::Busy);
            QVERIFY(w.busy());
            QVERIFY(!w.error.isEmpty());
            QVERIFY(other.releaseLock());
        }
        QCOMPARE(pragma(*r.library, "busy_timeout").toInt(), Library::kBusyTimeoutMs);
    }

    void writeNowReportsAUniqueViolation()
    {
        QTemporaryDir tmp;
        auto r = Library::open(tmp.path());
        QSqlDatabase db = r.library->database();
        QVERIFY(QSqlQuery(db).exec("CREATE TEMP TABLE names (name TEXT UNIQUE)"));
        const auto insert = [&] {
            QSqlQuery q(db);
            q.prepare("INSERT INTO names (name) VALUES ('Amazing Grace')");
            return Library::writeNow(db, q);
        };
        const Library::WriteNow first = insert();
        QVERIFY(first.ok());
        QCOMPARE(first.rowsAffected, 1);
        QCOMPARE(insert().outcome, Library::WriteNow::Outcome::UniqueViolation);
        QCOMPARE(pragma(*r.library, "busy_timeout").toInt(), Library::kBusyTimeoutMs);
    }

    void writeNowReportsOtherErrors()
    {
        QTemporaryDir tmp;
        auto r = Library::open(tmp.path());
        QSqlDatabase db = r.library->database();
        QSqlQuery q(db);
        q.prepare("INSERT INTO no_such_table (x) VALUES (1)");
        const Library::WriteNow w = Library::writeNow(db, q);
        QCOMPARE(w.outcome, Library::WriteNow::Outcome::Failed);
        QVERIFY(!w.error.isEmpty());
    }

    // #612. The copy of a damaged setting has the same bytes, even if the text isn't valid UTF-8.
    void copySettingKeepsTheBytesAndNeverOverwrites()
    {
        QTemporaryDir tmp;
        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::None);
        QSqlQuery q(r.library->database());
        QVERIFY(q.exec("INSERT INTO setting (key, value) VALUES ('list', CAST(x'7BFF00FE' AS TEXT))"));
        QVERIFY(r.library->copySetting("list", "kept").ok());
        const auto keptBytes = [&] {
            return q.exec("SELECT hex(value) FROM setting WHERE key = 'kept'") && q.next() ? q.value(0).toString() : QString();
        };
        QCOMPARE(keptBytes(), "7BFF00FE");

        QVERIFY(r.library->setSetting("list", "other").ok());
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't copy setting list"));
        QVERIFY(!r.library->copySetting("list", "kept").ok());
        QCOMPARE(keptBytes(), "7BFF00FE");

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't copy setting missing"));
        QVERIFY(!r.library->copySetting("missing", "copy").ok());
    }

    // #133: setSetting runs on the GUI thread (e.g. ServiceList::openService), so it never
    // waits on another program's write lock.
    void setSettingDoesNotWaitForALockHeldElsewhere()
    {
        QTemporaryDir tmp;
        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::None);
        QVERIFY(r.library->setSetting("church.name", "Grace Church").ok());
        {
            OtherProgram other(tmp.path());
            QVERIFY(other.holdWriteLock());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting church\\.name"));
            QElapsedTimer t;
            t.start();
            const Library::WriteNow w = r.library->setSetting("church.name", "Changed");
            QVERIFY(!w.ok());
            QVERIFY(w.busy());
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QCOMPARE(r.library->setting("church.name"), QStringLiteral("Grace Church"));
            QVERIFY(other.releaseLock());
        }
        QCOMPARE(pragma(*r.library, "busy_timeout").toInt(), Library::kBusyTimeoutMs);
        QVERIFY(r.library->setSetting("church.name", "Changed").ok());
        QCOMPARE(r.library->setting("church.name"), QStringLiteral("Changed"));
    }

    // #324: The other program releases its lock when it is destroyed, even if a failed check skipped releaseLock().
    void otherProgramReleasesItsLockWhenItGoes_data()
    {
        QTest::addColumn<bool>("write");
        QTest::newRow("write lock") << true;
        QTest::newRow("read lock") << false;
    }

    void otherProgramReleasesItsLockWhenItGoes()
    {
        QFETCH(bool, write);
        QTemporaryDir tmp;
        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::None);
        // In rollback-journal mode, a reader's shared lock also blocks writes, so both locks appear.
        QSqlQuery mode(r.library->database());
        QVERIFY(mode.exec("PRAGMA journal_mode = DELETE") && mode.next());
        QCOMPARE(mode.value(0).toString().toLower(), QStringLiteral("delete"));
        mode.finish();
        {
            OtherProgram other(tmp.path());
            QVERIFY(write ? other.holdWriteLock() : other.holdReadLock());
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't save setting church\\.name"));
            QVERIFY(r.library->setSetting("church.name", "Grace Church").busy());
        }
        QVERIFY(r.library->setSetting("church.name", "Grace Church").ok());
    }

    // A read in WAL mode can also be busy while another process recovers the log. SQLite then returns an
    // extended code.
    void everyBusyCodeCounts()
    {
        const auto busy = [](const QString &code) {
            return Library::isBusy(QSqlError({}, {}, QSqlError::StatementError, code));
        };
        QVERIFY(busy("5"));      // SQLITE_BUSY
        QVERIFY(busy("261"));    // SQLITE_BUSY_RECOVERY
        QVERIFY(busy("517"));    // SQLITE_BUSY_SNAPSHOT
        QVERIFY(!busy("1"));     // SQLITE_ERROR
        QVERIFY(!busy("2067"));  // SQLITE_CONSTRAINT_UNIQUE
        QVERIFY(!busy(QString()));
    }

    // Code that writes back what it read must tell a missing setting from one it couldn't read. It must also
    // tell a failed read worth retrying from one that isn't (#610).
    void readingASettingNowSaysWhyItFailed()
    {
        QTemporaryDir tmp;
        auto r = Library::open(tmp.path());
        QCOMPARE(r.error, E::None);
        QVERIFY(r.library->setSetting("church.name", "Grace Church").ok());
        QCOMPARE(r.library->readSettingNow("church.name").value, "Grace Church");
        const Library::SettingRead missing = r.library->readSettingNow("church.city");
        QVERIFY(missing.value.isEmpty() && missing.error.isEmpty() && !missing.busy);

        QVERIFY(useRollbackJournal(*r.library));
        {
            OtherProgram other(tmp.path());
            QVERIFY(other.holdExclusiveLock());
            QElapsedTimer t;
            t.start();
            const Library::SettingRead locked = r.library->readSettingNow("church.name");
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());
            QVERIFY(locked.busy);
            QVERIFY(!locked.error.isEmpty());
        }
        QCOMPARE(r.library->readSettingNow("church.name").value, "Grace Church");
        QCOMPARE(pragma(*r.library, "busy_timeout").toInt(), Library::kBusyTimeoutMs);

        QVERIFY(UnreadableTable(r.library->database(), "setting").hide());
        const Library::SettingRead unreadable = r.library->readSettingNow("church.name");
        QVERIFY(!unreadable.error.isEmpty());
        QVERIFY(!unreadable.busy);
    }

    void openingTwiceSkipsTheBackup()
    {
        QTemporaryDir tmp;
        { Library::open(tmp.path()); }
        { Library::open(tmp.path()); }   // already current: no migration, so no copy
        const QStringList copies = QDir(tmp.path()).entryList({"library.sqlite.before-*"});
        QVERIFY2(copies.isEmpty(), qPrintable(copies.join(", ")));
    }
};

// With --hold-library <folder>, this binary stands in for a second Visualis process (#109).
CHILDPROCESS_TEST_MAIN(LibraryTest, QTEST_QAPP_SETUP(QCoreApplication), "--hold-library", 1, holdLibraryChild)
#include "tst_library.moc"
