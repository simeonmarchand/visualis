#include "scripture/biblesource.h"

#include "testbibles.h"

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

// Which database answers for a translation (#418). All the text is made up.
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
        m_texts = {m_dir.filePath("bibles.sqlite"), m_dir.filePath("installed.sqlite"), {"RVX"}, 1};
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

    // A restored backup may lack the row of a text that's still here. Without the row there's no
    // record of why the church may show it.
    void textThatIsntRegisteredIsNeverShown()
    {
        BibleSource source(m_texts);
        QVERIFY2(textOf(source, "OLD").contains("no bundled translation"), qPrintable(textOf(source, "OLD")));
        QCOMPARE(source.findVerses("OLD", "row", 10).total, 0);
    }

    // A later build may bundle one the church installed: the church's keeps the abbreviation.
    void anInstalledOneComesBeforeABundledOne()
    {
        BibleTexts texts = m_texts;
        QCOMPARE(textOf(*std::make_unique<BibleSource>(texts), "ASV"), "Bundled too.");
        texts.installed << "ASV";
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

    void textThatIsntOnThisMacSaysSo_data()
    {
        QTest::addColumn<QByteArray>("file");
        QTest::newRow("missing") << QByteArray();
        QTest::newRow("damaged") << QByteArray(5000, 'x');
    }

    void textThatIsntOnThisMacSaysSo()
    {
        QFETCH(QByteArray, file);
        BibleTexts texts = m_texts;
        texts.installedPath = m_dir.filePath("other.sqlite");
        QFile::remove(texts.installedPath);
        if (!file.isEmpty()) {
            QFile f(texts.installedPath);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(file) == file.size());
        }
        BibleSource source(texts);
        QCOMPARE(textOf(source, "RVX"), "RVX isn't installed on this Mac.");
        QCOMPARE(source.findVerses("RVX", "palabra", 10).total, 0);
        QCOMPARE(textOf(source, "KJV"), "Bundled word.");
        QVERIFY(file.isEmpty() ? !QFileInfo::exists(texts.installedPath) : true);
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
