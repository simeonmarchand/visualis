#include "scripture/installedbibles.h"

#include "library/backup.h"
#include "library/fileswap.h"
#include "library/library.h"
#include "otherprogram.h"
#include "testbibles.h"

#include <QDir>
#include <QDirIterator>
#include <QScopeGuard>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>

using namespace visualis;

namespace {

UsfxImport verse(const QString &text)
{
    UsfxImport out;
    out.verses << UsfxVerse{QStringLiteral("JHN"), 3, 16, 16, true, text, text};
    return out;
}

BundledTranslation openLicense(const QString &abbrev, const QString &name = QStringLiteral("Test Bible"))
{
    return {abbrev, name, QStringLiteral("open_license"), abbrev, name + QStringLiteral(", © 2020 Test Press, CC BY 4.0"),
            QStringLiteral("test_usfx.xml")};
}

} // namespace

// Tests the church's installed translations (#418). All the text is made up.
class InstalledBiblesTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
    QString m_path;

    QString textOf(const QString &abbrev) const
    {
        BundledSource source(m_path);
        const PassageResult r = source.verses(abbrev, {VerseRange{QStringLiteral("JHN"), 3, 16, 3, 16}});
        return r.ok() && !r.passage.verses.isEmpty() ? r.passage.verses.first().text : QString();
    }

    std::optional<BibleTranslation> row(const QString &abbrev) const
    {
        for (const BibleTranslation &t : TranslationStore(*m_library).list())
            if (t.abbrev == abbrev)
                return t;
        return std::nullopt;
    }

    TranslationStore::Result install(const BundledTranslation &t, const QString &text)
    {
        const auto staged = StagedBibles::withTranslation(m_path, t, verse(text));
        return staged->ok() ? staged->commit(*m_library) : TranslationStore::Result{false, staged->error()};
    }

    TranslationStore::Result remove(const QString &abbrev)
    {
        const auto staged = StagedBibles::without(m_path, abbrev);
        return staged->ok() ? staged->commit(*m_library) : TranslationStore::Result{false, staged->error()};
    }

    // The files in the library folder other than the library's own.
    QStringList installedFiles() const
    {
        QStringList out;
        for (const QString &name : QDir(m_library->folder()).entryList({QStringLiteral("installed-bibles*")}, QDir::Files))
            out << name;
        return out;
    }

    static void withDatabase(const QString &path, const std::function<void(QSqlDatabase &)> &change)
    {
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "changes-the-bibles");
            db.setDatabaseName(path);
            QVERIFY(db.open());
            change(db);
            db.close();
        }
        QSqlDatabase::removeDatabase("changes-the-bibles");
    }

private slots:
    void init()
    {
        m_library.reset();
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        Library::OpenResult r = Library::open(m_dir->filePath(QStringLiteral("library")));
        QVERIFY2(r.library, qPrintable(r.message));
        m_library = std::move(r.library);
        QVERIFY(TranslationStore(*m_library).registerBundled({testTranslation("KJV"), testTranslation("BSB")}).ok);
        m_path = installedBiblesPath(m_library->folder());
    }
    void cleanup() { m_library.reset(); }

    void anInstalledTranslationHasItsTextAndItsLicense()
    {
        QVERIFY(readInstalledBibles(m_path).translations.isEmpty());
        const TranslationStore::Result r = install(openLicense("RVX"), "Porque de tal manera.");
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(textOf("RVX"), "Porque de tal manera.");
        const InstalledBibles read = readInstalledBibles(m_path);
        QCOMPARE(read.state, InstalledBibles::State::Ok);
        QCOMPARE(read.translations, QList<BundledTranslation>{openLicense("RVX")});
        const auto t = row("RVX");
        QVERIFY(t);
        QCOMPARE(t->source, "installed");
        QCOMPARE(t->licenseBasis, "open_license");
        QCOMPARE(t->attributionFull, "Test Bible, © 2020 Test Press, CC BY 4.0");
        QVERIFY(t->enabled);
        QCOMPARE(installedFiles(), QStringList{"installed-bibles.sqlite"});
    }

    void aSecondOneLeavesTheFirst()
    {
        QVERIFY(install(openLicense("ONE"), "First.").ok);
        QVERIFY(install(openLicense("TWO"), "Second.").ok);
        QCOMPARE(textOf("ONE"), "First.");
        QCOMPARE(textOf("TWO"), "Second.");
    }

    void installingItAgainReplacesIt_data()
    {
        QTest::addColumn<QString>("before");
        QTest::addColumn<QString>("after");
        QTest::newRow("Latin") << "RVX" << "rvx";
        // SQLite's NOCASE ignores the case of ASCII letters only.
        QTest::newRow("Cyrillic") << "СИН" << "син";
        QTest::newRow("accented") << "RÉV" << "rév";
    }

    void installingItAgainReplacesIt()
    {
        QFETCH(QString, before);
        QFETCH(QString, after);
        QVERIFY(install(openLicense(before), "Old.").ok);
        const QString id = row(before)->id;
        // Abbreviations match in any case.
        const TranslationStore::Result r = install(openLicense(after, "New Name"), "New.");
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(textOf(after), "New.");
        QCOMPARE(readInstalledBibles(m_path).translations.size(), 1);
        QCOMPARE(TranslationStore(*m_library).list().size(), 3);
        QCOMPARE(row(after)->id, id);
        QCOMPARE(row(after)->name, "New Name");
        QVERIFY(remove(before).ok);
        QCOMPARE(readInstalledBibles(m_path).translations.size(), 0);
    }

    void removingItTakesTheTextAndTheRow()
    {
        QVERIFY(install(openLicense("ONE"), "First.").ok);
        QVERIFY(install(openLicense("TWO"), "Second.").ok);
        QVERIFY(TranslationStore(*m_library).setDefaultTranslation("ONE").ok);
        const TranslationStore::Result r = remove("ONE");
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(!row("ONE"));
        QCOMPARE(textOf("ONE"), "");
        QCOMPARE(textOf("TWO"), "Second.");
        QCOMPARE(m_library->setting(TranslationStore::kDefaultSetting), "KJV");
    }

    void removingAnotherLeavesTheDefault()
    {
        QVERIFY(install(openLicense("ONE"), "First.").ok);
        QVERIFY(TranslationStore(*m_library).setDefaultTranslation("BSB").ok);
        QVERIFY(remove("ONE").ok);
        QCOMPARE(m_library->setting(TranslationStore::kDefaultSetting), "BSB");
    }

    void onlyAnInstalledOneCanBeRemoved()
    {
        QVERIFY(!remove("KJV").ok);
        QVERIFY(row("KJV"));
        QVERIFY(!remove("NONE").ok);
    }

    // A library restored on another Mac has the row and no text.
    void oneWithoutItsTextCanBeRemovedAndInstalledAgain()
    {
        QVERIFY(install(openLicense("ONE"), "First.").ok);
        QVERIFY(install(openLicense("TWO"), "Second.").ok);
        QVERIFY(QFile::remove(m_path));
        const TranslationStore::Result r = remove("ONE");
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(!row("ONE"));
        QVERIFY(install(openLicense("TWO"), "Again.").ok);
        QCOMPARE(textOf("TWO"), "Again.");
    }

    void whatCantBeInstalledSaysWhy_data()
    {
        QTest::addColumn<BundledTranslation>("t");
        QTest::addColumn<QString>("says");
        const BundledTranslation good = openLicense("RVX");
        const auto with = [&](auto change) {
            BundledTranslation t = good;
            change(t);
            return t;
        };
        QTest::newRow("good") << good << "";
        QTest::newRow("public domain needs no attribution")
            << with([](auto &t) { t.licenseBasis = "public_domain"; t.attributionFull.clear(); }) << "";
        QTest::newRow("no abbreviation") << with([](auto &t) { t.abbrev = " "; }) << "abbreviation";
        QTest::newRow("a long abbreviation") << with([](auto &t) { t.abbrev = "ABCDEFGHIJKLM"; }) << "12";
        QTest::newRow("a space in it") << with([](auto &t) { t.abbrev = "RV X"; }) << "letters";
        QTest::newRow("vowel signs") << with([](auto &t) { t.abbrev = "हिंदी"; }) << "";
        QTest::newRow("a vowel sign first") << with([](auto &t) { t.abbrev = "िह"; }) << "letters";
        QTest::newRow("no name") << with([](auto &t) { t.name = " "; }) << "name";
        QTest::newRow("no basis") << with([](auto &t) { t.licenseBasis.clear(); }) << "why the church may use it";
        QTest::newRow("a basis for copyrighted text")
            << with([](auto &t) { t.licenseBasis = "publisher_license"; }) << "why the church may use it";
        QTest::newRow("an open license without attribution")
            << with([](auto &t) { t.attributionFull = " "; }) << "attribution";
        QTest::newRow("a bundled one's abbreviation") << with([](auto &t) { t.abbrev = "kjv"; }) << "comes with Visualis";
        QTest::newRow("another one's abbreviation") << with([](auto &t) { t.abbrev = "esv"; }) << "already has";
    }

    void whatCantBeInstalledSaysWhy()
    {
        QFETCH(BundledTranslation, t);
        QFETCH(QString, says);
        BibleTranslation esv{{}, "ESV", "An API's", "api_esv", "{}", "api_terms", "ESV", {}, true};
        QVERIFY(TranslationStore(*m_library).save(esv).ok);
        const QString problem = installProblem(TranslationStore(*m_library).list(), t);
        if (says.isEmpty()) {
            QCOMPARE(problem, "");
            return;
        }
        QVERIFY2(problem.contains(says), qPrintable(problem));
        // The commit refuses it too, whatever the dialog accepted.
        const auto before = TranslationStore(*m_library).list();
        QVERIFY(!install(t, "Text.").ok);
        QCOMPARE(TranslationStore(*m_library).list(), before);
        QCOMPARE(installedFiles(), QStringList{});
    }

    void aLockedLibraryLeavesEverythingAsItWas()
    {
        QVERIFY(install(openLicense("RVX"), "Old.").ok);
        {
            OtherProgram other(m_library->folder());
            QVERIFY(other.holdWriteLock());
            const TranslationStore::Result replaced = install(openLicense("RVX", "New"), "New.");
            QVERIFY(replaced.busy);
            const TranslationStore::Result removed = remove("RVX");
            QVERIFY(removed.busy);
        }
        QCOMPARE(textOf("RVX"), "Old.");
        QCOMPARE(row("RVX")->name, "Test Bible");
        QCOMPARE(installedFiles(), QStringList{"installed-bibles.sqlite"});
    }

    // The row can fail when it's written, or only at the commit, after the file was swapped.
    void aRowThatCantBeSavedLeavesEverythingAsItWas_data()
    {
        QTest::addColumn<QString>("trigger");
        QTest::newRow("when it's written") << "SELECT RAISE(ABORT, 'no')";
        QTest::newRow("at the commit") << "INSERT INTO child VALUES (99)";
    }

    void aRowThatCantBeSavedLeavesEverythingAsItWas()
    {
        QFETCH(QString, trigger);
        QVERIFY(install(openLicense("RVX"), "Old.").ok);
        QSqlQuery q(m_library->database());
        QVERIFY(q.exec("CREATE TABLE parent (id INTEGER PRIMARY KEY)"));
        QVERIFY(q.exec("CREATE TABLE child (p INTEGER REFERENCES parent(id) DEFERRABLE INITIALLY DEFERRED)"));
        for (const char *event : {"INSERT", "UPDATE", "DELETE"})
            QVERIFY(q.exec(QStringLiteral("CREATE TRIGGER fail_%1 AFTER %1 ON bible_translation BEGIN %2; END").arg(event, trigger)));
        QVERIFY(!install(openLicense("RVX", "New"), "New.").ok);
        QCOMPARE(textOf("RVX"), "Old.");
        QVERIFY(!install(openLicense("TWO"), "Second.").ok);
        QCOMPARE(textOf("TWO"), "");
        QVERIFY(!remove("RVX").ok);
        QCOMPARE(textOf("RVX"), "Old.");
        QCOMPARE(row("RVX")->name, "Test Bible");
        QCOMPARE(installedFiles(), QStringList{"installed-bibles.sqlite"});
    }

    // The new file can't be written, as on a full disk.
    void aFileThatCantBeWrittenLeavesEverythingAsItWas()
    {
#ifdef Q_OS_WIN
        QSKIP("A folder's permissions don't stop writes on Windows.");
#endif
        QVERIFY(install(openLicense("RVX"), "Old.").ok);
        const auto was = QFile::permissions(m_library->folder());
        QVERIFY(QFile::setPermissions(m_library->folder(), QFile::ReadOwner | QFile::ExeOwner));
        const auto staged = StagedBibles::withTranslation(m_path, openLicense("TWO"), verse("Second."));
        QVERIFY(QFile::setPermissions(m_library->folder(), was));
        QVERIFY(!staged->ok());
        QVERIFY2(staged->error().contains("couldn't be written"), qPrintable(staged->error()));
        QCOMPARE(textOf("RVX"), "Old.");
        QCOMPARE(installedFiles(), QStringList{"installed-bibles.sqlite"});
    }

    void aStoppedOrAbandonedInstallLeavesNothing()
    {
        const std::atomic_bool stop = true;
        QVERIFY(!StagedBibles::withTranslation(m_path, openLicense("RVX"), verse("Text."), &stop)->ok());
        QVERIFY(StagedBibles::withTranslation(m_path, openLicense("RVX"), verse("Text."))->ok());   // then let go
        QCOMPARE(installedFiles(), QStringList{});
        QVERIFY(!row("RVX"));
    }

    void aCrashedInstallsFileIsReplaced()
    {
        QFile left(QDir(m_library->folder()).filePath("installed-bibles.sqlite.partial"));
        QVERIFY(left.open(QIODevice::WriteOnly) && left.write("half") == 4);
        left.close();
        QCOMPARE(readInstalledBibles(m_path).state, InstalledBibles::State::Ok);
        const TranslationStore::Result r = install(openLicense("RVX"), "Text.");
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(installedFiles(), QStringList{"installed-bibles.sqlite"});
    }

    // The damaged file is kept under another name, because the app never deletes what it can't read.
    void aDamagedFileIsReportedAndSetAsideByTheNextInstall()
    {
        QVERIFY(install(openLicense("RVX"), "Old.").ok);
        QFile f(m_path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(QByteArray(5000, 'x')) == 5000);
        f.close();
        QCOMPARE(readInstalledBibles(m_path).state, InstalledBibles::State::Damaged);
        const TranslationStore::Result r = install(openLicense("RVX"), "New.");
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(readInstalledBibles(m_path).state, InstalledBibles::State::Ok);
        QCOMPARE(textOf("RVX"), "New.");
        QCOMPARE(installedFiles(), (QStringList{"installed-bibles.sqlite", "installed-bibles.sqlite.damaged"}));
    }

    // Another program, such as a backup tool, can lock the file. The lock doesn't mean the file is damaged, so
    // the other translations in it must not be dropped for a new file.
    void aFileThatCantBeReadNowIsLeftAlone_data()
    {
        QTest::addColumn<bool>("locked");
        QTest::newRow("locked by another program") << true;
        QTest::newRow("not permitted") << false;
    }

    void aFileThatCantBeReadNowIsLeftAlone()
    {
        QFETCH(bool, locked);
#ifdef Q_OS_WIN
        if (!locked)
            QSKIP("A file's permissions don't stop reads on Windows.");
#endif
        QVERIFY(install(openLicense("ONE"), "First.").ok);
        QVERIFY(install(openLicense("TWO"), "Second.").ok);
        const auto was = QFile::permissions(m_path);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "holds-the-bibles");
            const auto close = qScopeGuard([&] {
                db.close();
                db = {};
                QSqlDatabase::removeDatabase("holds-the-bibles");
                QFile::setPermissions(m_path, was);
            });
            if (locked) {
                db.setDatabaseName(m_path);
                QVERIFY(db.open());
                QVERIFY(QSqlQuery(db).exec("BEGIN EXCLUSIVE"));
            } else {
                QVERIFY(QFile::setPermissions(m_path, {}));
            }
            QCOMPARE(readInstalledBibles(m_path).state, InstalledBibles::State::Unreadable);
            const TranslationStore::Result installed = install(openLicense("TWO"), "New.");
            QVERIFY(!installed.ok);
            QVERIFY2(installed.error.contains("can't be read right now"), qPrintable(installed.error));
            QVERIFY(!remove("ONE").ok);
        }
        QVERIFY(row("ONE"));
        QCOMPARE(textOf("ONE"), "First.");
        QCOMPARE(textOf("TWO"), "Second.");
        QCOMPARE(installedFiles(), QStringList{"installed-bibles.sqlite"});
    }

    // commit() runs on the GUI thread. On a disk without hard links, keeping the old file means copying it.
    void theOldFileIsKeptBeforeTheCommit()
    {
        QVERIFY(install(openLicense("RVX"), "Old.").ok);
        const QString previous = m_path + ".previous";
        {
            const auto staged = StagedBibles::withTranslation(m_path, openLicense("RVX"), verse("New."));
            QVERIFY(QFileInfo::exists(previous));
            QVERIFY(staged->commit(*m_library).ok);
        }
        QVERIFY(!QFileInfo::exists(previous));
        QCOMPARE(textOf("RVX"), "New.");
        StagedBibles::withTranslation(m_path, openLicense("RVX"), verse("Let go."));
        QVERIFY(!QFileInfo::exists(previous));
        QCOMPARE(textOf("RVX"), "New.");
    }

    void anOldFileThatCantBePutBackIsKept()
    {
        const auto write = [](const QString &path, const QByteArray &bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        const QString path = m_dir->filePath("text.sqlite");
        QVERIFY(write(path, "old"));
        {
            FileSwap swap(path);
            QVERIFY(write(swap.newFile(), "new"));
            QCOMPARE(swap.prepare(), "");
            QCOMPARE(swap.swapIn(), "");
            // A file can't be renamed over a folder.
            QVERIFY(QFile::remove(path) && QDir().mkpath(path + "/in the way"));
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("couldn't put back"));
        }
        FileSwap next(path);   // the next change clears what a crash left
        QFile kept(path + ".unrestored");
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), "old");
    }

    void eachDamagedFileIsKept()
    {
        for (const char *junk : {"first", "second"}) {
            QFile f(m_path);
            QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(QByteArray(junk).repeated(500)) > 0);
            f.close();
            QVERIFY(install(openLicense("RVX"), "New.").ok);
        }
        QCOMPARE(installedFiles(), (QStringList{"installed-bibles.sqlite", "installed-bibles.sqlite.damaged",
                                                "installed-bibles.sqlite.damaged-2"}));
    }

    void aNewerVisualissFileIsLeftAlone()
    {
        QVERIFY(install(openLicense("RVX"), "Old.").ok);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "newer");
            db.setDatabaseName(m_path);
            QVERIFY(db.open());
            QVERIFY(QSqlQuery(db).exec("PRAGMA user_version = 99"));
            db.close();
        }
        QSqlDatabase::removeDatabase("newer");
        QCOMPARE(readInstalledBibles(m_path).state, InstalledBibles::State::TooNew);
        const TranslationStore::Result r = install(openLicense("TWO"), "Second.");
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains("newer"), qPrintable(r.error));
        QVERIFY(!remove("RVX").ok);
        QVERIFY(row("RVX"));
    }

    void aRowFollowsItsTextsOwnRecord()
    {
        QVERIFY(install(openLicense("RVX"), "Text.").ok);
        // This is the state after a crash cuts off a replacement, or after an older backup is restored.
        BibleTranslation old = *row("RVX");
        old.name = "Older name";
        old.attributionFull = "Older notice";
        QVERIFY(TranslationStore(*m_library).save(old).ok);
        const auto before = m_library->changeCount();
        QVERIFY(refreshInstalled(*m_library, readInstalledBibles(m_path).translations).ok);
        QCOMPARE(row("RVX")->name, "Test Bible");
        QCOMPARE(row("RVX")->attributionFull, "Test Bible, © 2020 Test Press, CC BY 4.0");
        QVERIFY(before != m_library->changeCount());
        // There's nothing to write the second time.
        const auto after = m_library->changeCount();
        QVERIFY(refreshInstalled(*m_library, readInstalledBibles(m_path).translations).ok);
        QCOMPARE(m_library->changeCount(), after);
    }

    // As a build before the fix for "СИН" and "син" left it.
    void theNewestOfTwoTextsWithOneAbbreviationCounts()
    {
        QVERIFY(install(openLicense("СИН", "Old"), "Old.").ok);
        withDatabase(m_path, [](QSqlDatabase &db) {
            QVERIFY(QSqlQuery(db).exec("INSERT INTO translation (abbrev, name, license_basis, attribution_short, "
                                       "attribution_full, source) VALUES ('син', 'New', 'public_domain', 'син', '', 'x')"));
        });
        for (int opened = 0; opened < 2; ++opened) {
            QVERIFY(refreshInstalled(*m_library, readInstalledBibles(m_path).translations).ok);
            QVERIFY(row("син"));
            QCOMPARE(row("син")->name, "New");
        }
    }

    // A backup has the row and not the text. Restoring it on the same Mac leaves the text in place.
    void aBackupLeavesTheTextOutAndARestoreKeepsIt()
    {
        QVERIFY(install(openLicense("RVX"), "Text.").ok);
        const QString folder = m_library->folder();
        const QString backups = m_dir->filePath("backups");
        QVERIFY(QDir().mkpath(backups));
        const QString id = backupLibraryId(*m_library);
        const BackupResult made = backUpLibrary({m_library->databasePath(), m_library->mediaPath(), id}, backups, 5,
                                                QDateTime::currentDateTimeUtc());
        QVERIFY2(made.ok(), qPrintable(made.error));
        QDirIterator files(backups, {"installed-bibles*"}, QDir::Files, QDirIterator::Subdirectories);
        QVERIFY(!files.hasNext());

        const RestoreResult staged = stageRestore(made.snapshot, folder);
        QVERIFY2(staged.ok(), qPrintable(staged.error));
        m_library.reset();
        const FinishResult finished = finishRestore(folder, id, backups, 5, QDateTime::currentDateTimeUtc().addSecs(5));
        QVERIFY2(finished.ok(), qPrintable(finished.error));
        m_library = Library::open(folder).library;
        QVERIFY(m_library);
        QVERIFY(row("RVX"));
        QCOMPARE(textOf("RVX"), "Text.");
    }

    // When a restore removes a text's row, this library has no license on record for that text.
    void textWithoutARowIsntRegistered()
    {
        QVERIFY(install(openLicense("RVX"), "Text.").ok);
        QVERIFY(TranslationStore(*m_library).remove(row("RVX")->id).ok);
        QVERIFY(refreshInstalled(*m_library, readInstalledBibles(m_path).translations).ok);
        QVERIFY(!row("RVX"));
    }
};

QTEST_GUILESS_MAIN(InstalledBiblesTest)
#include "tst_installedbibles.moc"
