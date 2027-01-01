#include "scripture/biblesource.h"

#include "testbibles.h"

#include <QElapsedTimer>
#include <QScopeGuard>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

UsfxImport verse(const QString &text, const QString &book = QStringLiteral("JHN"))
{
    UsfxImport out;
    out.verses << UsfxVerse{book, 1, 1, 1, true, text, text};
    return out;
}

const QList<VerseRange> kJohn = {VerseRange{QStringLiteral("JHN"), 1, 1, 1, 1}};

} // namespace

// Tests which database is read for a translation (#418). All the text is made up.
class BibleSourceTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    BibleTexts m_texts;

    static QString textOf(BibleSource &source, const QString &translation)
    {
        const PassageResult r = source.verses(translation, kJohn);
        return r.ok() ? r.passage.verses.first().text : r.error;
    }

private slots:
    void initTestCase()
    {
        m_texts = {m_dir.filePath("bibles.sqlite"), m_dir.filePath("installed.sqlite"), {{"RVX"}}, 1};
        QCOMPARE(writeTestBibles(m_texts.bundledPath, {{"KJV", verse("Bundled word.")}, {"ASV", verse("Bundled too.")}}), "");
        QCOMPARE(writeTestBibles(m_texts.installedPath, {{"RVX", verse("Palabra instalada.")}, {"OLD", verse("No row.")},
                                                         {"ASV", verse("Installed instead.")}}), "");
    }

    void eachTranslationComesFromItsOwnDatabase()
    {
        BibleSource source(m_texts);
        QCOMPARE(textOf(source, "KJV"), "Bundled word.");
        QCOMPARE(textOf(source, "RVX"), "Palabra instalada.");
        QCOMPARE(textOf(source, "rvx"), "Palabra instalada.");
        QCOMPARE(source.countingTranslation(), "KJV");
    }

    // A restored backup may lack the row of a text that's still on this Mac. Without the row, there's
    // no record of why the church may show it.
    void textThatIsntRegisteredIsNeverShown()
    {
        BibleSource source(m_texts);
        QVERIFY2(textOf(source, "OLD").contains("no bundled translation"), qPrintable(textOf(source, "OLD")));
        QCOMPARE(source.findVerses("OLD", "row", 10).total, 0);
    }

    // A later build may bundle a translation the church installed. The church's copy keeps the abbreviation.
    void anInstalledOneComesBeforeABundledOne()
    {
        BibleTexts texts = m_texts;
        QCOMPARE(textOf(*std::make_unique<BibleSource>(texts), "ASV"), "Bundled too.");
        texts.installed << InstalledText{"ASV"};
        QCOMPARE(textOf(*std::make_unique<BibleSource>(texts), "ASV"), "Installed instead.");
    }

    void searchLooksInTheTranslationsOwnDatabase()
    {
        BibleSource source(m_texts);
        QCOMPARE(source.findVerses("rvx", "palabra", 10).total, 1);
        QCOMPARE(source.findVerses("KJV", "palabra", 10).total, 0);
        QCOMPARE(source.findVerses("KJV", "bundled", 10).total, 1);
    }

    void aMissingBookIsReported()
    {
        BibleSource source(m_texts);
        const PassageResult r = source.verses("RVX", {VerseRange{"GEN", 1, 1, 1, 1}});
        QCOMPARE(r.error, "RVX doesn't have Genesis.");
    }

    void textThatIsntHereSaysWhy_data()
    {
        QTest::addColumn<TextState>("state");
        QTest::addColumn<QString>("says");
        QTest::newRow("not on this Mac") << TextState::NotOnMac << "RVX isn't installed on this Mac.";
        QTest::newRow("damaged") << TextState::Damaged << "The text of RVX is damaged.";
        QTest::newRow("too new") << TextState::TooNew << "A newer Visualis installed RVX.";
        QTest::newRow("unreadable") << TextState::Unreadable << "The text of RVX can't be read right now.";
    }

    void textThatIsntHereSaysWhy()
    {
        QFETCH(TextState, state);
        QFETCH(QString, says);
        BibleTexts texts = m_texts;
        texts.installed = {{"RVX", state}};
        BibleSource source(texts);
        QCOMPARE(textOf(source, "rvx"), says);
        QCOMPARE(source.findVerses("RVX", "palabra", 10).total, 0);
        QCOMPARE(textOf(source, "KJV"), "Bundled word.");
    }

    void aFileLockedForAMomentIsReadAgain_data()
    {
        QTest::addColumn<bool>("openBefore");
        QTest::newRow("before it's opened") << false;
        QTest::newRow("after it's opened") << true;
    }

    void aFileLockedForAMomentIsReadAgain()
    {
        QFETCH(bool, openBefore);
        BibleSource source(m_texts);
        if (openBefore)
            QCOMPARE(source.findVerses("RVX", "palabra", 10).total, 1);
        QVERIFY(!source.takeUnreadable());
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "holds-the-bibles");
            db.setDatabaseName(m_texts.installedPath);
            QVERIFY(db.open());
            QVERIFY(QSqlQuery(db).exec("BEGIN EXCLUSIVE"));
            QElapsedTimer timer;
            timer.start();
            QCOMPARE(textOf(source, "RVX"), "The text of RVX can't be read right now.");
            QVERIFY(timer.elapsed() < 2500);   // SQLite would wait 5 s
            QVERIFY(source.takeUnreadable());
            QVERIFY(!source.takeUnreadable());
            QCOMPARE(source.findVerses("RVX", "palabra", 10).total, 0);
            QVERIFY(source.takeUnreadable());
            // What SQLite can't read isn't what the translation lacks.
            QCOMPARE(source.verses("RVX", {VerseRange{"GEN", 1, 1, 1, 1}}).error, "The text of RVX can't be read right now.");
            QVERIFY(source.takeUnreadable());
            db.close();
        }
        QSqlDatabase::removeDatabase("holds-the-bibles");
        QCOMPARE(textOf(source, "RVX"), "Palabra instalada.");
        QVERIFY(!source.takeUnreadable());
    }

    // A lock may only delay what was never read.
    void whatWasReadIsStillThereDuringALock()
    {
        BibleSource source(m_texts);
        const QList<VerseRange> genesis = {VerseRange{"GEN", 1, 1, 1, 1}};
        QCOMPARE(textOf(source, "RVX"), "Palabra instalada.");
        QCOMPARE(source.verses("RVX", genesis).error, "RVX doesn't have Genesis.");
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "holds-the-bibles");
        const auto close = qScopeGuard([&] {
            db.close();
            db = {};
            QSqlDatabase::removeDatabase("holds-the-bibles");
        });
        db.setDatabaseName(m_texts.installedPath);
        QVERIFY(db.open());
        QVERIFY(QSqlQuery(db).exec("BEGIN EXCLUSIVE"));
        QCOMPARE(textOf(source, "rvx"), "Palabra instalada.");
        QVERIFY(source.takeUnreadable());   // it may have been replaced, so it's looked up again later
        QCOMPARE(source.verses("RVX", genesis).error, "RVX doesn't have Genesis.");
        QCOMPARE(source.verses("RVX", {VerseRange{"JHN", 1, 2, 1, 2}}).error, "The text of RVX can't be read right now.");

        // Another translation was installed.
        BibleTexts texts = m_texts;
        texts.revision = 2;
        texts.installed << InstalledText{"ASV"};
        source.setTexts(texts);
        QCOMPARE(textOf(source, "RVX"), "Palabra instalada.");
        // RVX was replaced.
        texts.installed = {{"ASV"}, {"RVX", TextState::Here, 1}};
        source.setTexts(texts);
        QCOMPARE(textOf(source, "RVX"), "The text of RVX can't be read right now.");
    }

    // A damaged file can be restored, or installed again, with other text.
    void whatWasReadIsForgottenOnceTheFileIsDamaged()
    {
        BibleTexts texts = m_texts;
        texts.installedPath = m_dir.filePath("damaged.sqlite");
        QVERIFY(QFile::copy(m_texts.installedPath, texts.installedPath));
        BibleSource source(texts);
        QCOMPARE(textOf(source, "RVX"), "Palabra instalada.");
        {
            QFile f(texts.installedPath);
            QVERIFY(f.open(QIODevice::ReadWrite) && f.seek(4096));   // the first page still opens
            const QByteArray junk(f.size() - 4096, '\xff');
            QCOMPARE(f.write(junk), junk.size());
        }
        ++texts.revision;
        source.setTexts(texts);
        QCOMPARE(textOf(source, "RVX"), "The text of RVX is damaged.");

        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "holds-the-bibles");
        const auto close = qScopeGuard([&] {
            db.close();
            db = {};
            QSqlDatabase::removeDatabase("holds-the-bibles");
        });
        db.setDatabaseName(texts.installedPath);
        QVERIFY(db.open());
        QVERIFY(QSqlQuery(db).exec("BEGIN EXCLUSIVE"));
        QCOMPARE(textOf(source, "RVX"), "The text of RVX can't be read right now.");
    }

    void anotherLibrarysVersesAreForgotten()
    {
        BibleSource source(m_texts);
        QCOMPARE(textOf(source, "RVX"), "Palabra instalada.");
        BibleTexts other = m_texts;
        other.installedPath = m_dir.filePath("not-there.sqlite");
        source.setTexts(other);
        QCOMPARE(textOf(source, "RVX"), "The text of RVX can't be read right now.");
    }

    // Trying again wouldn't help, and each time it renders the whole service.
    void onlyALockIsTriedAgain()
    {
        BibleTexts texts = m_texts;
        texts.installedPath = m_dir.filePath("broken.sqlite");
        QVERIFY(QFile::copy(m_texts.installedPath, texts.installedPath));
        BibleSource source(texts);
        QCOMPARE(source.findVerses("RVX", "palabra", 10).total, 1);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", "breaks-the-bibles");
            db.setDatabaseName(texts.installedPath);
            QVERIFY(db.open());
            QVERIFY(QSqlQuery(db).exec("DROP TABLE verse"));
            db.close();
        }
        QSqlDatabase::removeDatabase("breaks-the-bibles");
        QCOMPARE(textOf(source, "RVX"), "The text of RVX can't be read right now.");
        QVERIFY(!source.takeUnreadable());
    }

    void aBookThatIsntThereIsntUnreadable()
    {
        BibleSource source(m_texts);
        QVERIFY(!source.verses("RVX", {VerseRange{"GEN", 1, 1, 1, 1}}).ok());
        QVERIFY(!source.takeUnreadable());
    }

    // #208
    void fetchedTextComesFromMemory()
    {
        BibleTexts texts = m_texts;
        texts.api = {{"NXT", "id-01"}, {"KJV", "id-02"}};
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const Verse word{"JHN", 1, 1, 1, true, "Fetched word.", "Fetched <i>word</i>."};
        texts.fetched = std::make_shared<const FetchedChapters>(
            FetchedChapters{{{"id-01", "JHN", 1}, {now, false, {word}}}, {{"id-01", "JHN", 2}, {now.addDays(-31), false, {word}}}});
        BibleSource source(texts);
        QCOMPARE(source.verses("nxt", kJohn).passage.verses, QList<Verse>{word});
        QCOMPARE(source.verses("NXT", {VerseRange{"JHN", 2, 1, 2, 1}}).error,
                 "John 2 in NXT is over 30 days old, so it has to be fetched again.");
        QCOMPARE(source.verses("NXT", {VerseRange{"JHN", 3, 1, 3, 1}}).error,
                 "John 3 in NXT hasn't been fetched from API.Bible yet.");
        // The registry decides which text a translation uses, even when a bundled one has the same abbreviation.
        QVERIFY(!source.verses("KJV", kJohn).ok());
        QCOMPARE(source.findVerses("NXT", "fetched", 10).total, 0);
        QCOMPARE(textOf(source, "RVX"), "Palabra instalada.");
        QVERIFY(!source.takeUnreadable());

        texts.fetched = nullptr;   // before the file was read
        source.setTexts(texts);
        QCOMPARE(textOf(source, "NXT"), "John 1 in NXT hasn't been fetched from API.Bible yet.");
    }

    void withNoneInstalledItReadsTheBundledOnes()
    {
        BibleSource source({m_texts.bundledPath});
        QCOMPARE(textOf(source, "KJV"), "Bundled word.");
        QVERIFY(textOf(source, "RVX").contains("no bundled translation"));
    }
};

QTEST_GUILESS_MAIN(BibleSourceTest)
#include "tst_biblesource.moc"
