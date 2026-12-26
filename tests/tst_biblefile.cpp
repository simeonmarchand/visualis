#include "scripture/biblefile.h"
#include "syntheticdeck.h"

#include <QDir>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

QByteArray usfx(const QByteArray &books)
{
    return "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<usfx>" + books + "</usfx>";
}

// A book of one chapter with one verse for each of `verses`.
QByteArray book(const QByteArray &code, const QList<QByteArray> &verses)
{
    QByteArray out = "<book id=\"" + code + "\"><c id=\"1\"/><p>";
    for (qsizetype i = 0; i < verses.size(); ++i)
        out += "<v id=\"" + QByteArray::number(i + 1) + "\"/>" + verses[i] + "<ve/>";
    return out + "</p></book>";
}

QByteArray wholeBible() { return usfx(book("GEN", {"One.", "Two."}) + book("MAT", {"Three."})); }

// A Bible with a book outside the canon that goes on for 200 reads. It asks the import to stop at the fifth.
class LongSkippedBook : public QIODevice
{
public:
    explicit LongSkippedBook(std::atomic_bool *stop) : m_stop(stop) { open(QIODevice::ReadOnly); }
    int reads = 0;

protected:
    qint64 readData(char *data, qint64 size) override
    {
        if (++reads > 200)
            return -1;
        if (reads == 5)
            *m_stop = true;
        const QByteArray chunk = reads == 1 ? QByteArray("<usfx><book id=\"TOB\">") : QByteArray("<a></a>").repeated(100);
        const qint64 n = qMin<qint64>(size, chunk.size());
        std::copy_n(chunk.constData(), n, data);
        return n;
    }
    qint64 writeData(const char *, qint64) override { return -1; }

private:
    std::atomic_bool *m_stop;
};

} // namespace

// Tests Bible files from outside (#418). All the text is made up.
class BibleFileTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_files = 0;

    QString file(const QByteArray &bytes, const QString &name = QStringLiteral("test_usfx.xml"))
    {
        QDir dir(m_dir.filePath(QString::number(++m_files)));
        dir.mkpath(QStringLiteral("."));
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size())
            qFatal("couldn't write the synthetic Bible");
        return f.fileName();
    }

    QString zip(const QMap<QString, QByteArray> &entries)
    {
        const QString path = m_dir.filePath(QStringLiteral("bible%1.zip").arg(++m_files));
        if (!syntheticdeck::write(path, entries))
            qFatal("couldn't write the synthetic zip");
        return path;
    }

private slots:
    void initTestCase() { QVERIFY(m_dir.isValid()); }

    void readsTheXml()
    {
        const BibleFile read = readBibleFile(file(wholeBible()));
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.books, 2);
        QCOMPARE(read.verses, 3);
        QCOMPARE(read.source, "test_usfx.xml");
        QCOMPARE(read.notice, "");
        QCOMPARE(read.text.verses.last().text, "Three.");
    }

    void readsTheZipAndItsNotice()
    {
        const QByteArray notice = "\xEF\xBB\xBF<html><head><title>Not this</title><style>p{}</style></head><body>"
                                  "<ul class='tnav'><li><a href='x'>&lt;</a></li></ul>"
                                  "<h1>Test Bible</h1>\n<p>Copyright &copy; 2020 Test&nbsp;Press<br />CC BY &amp; free, "
                                  "caf&#233; &#x2014; ok</p></body></html>";
        const BibleFile read = readBibleFile(zip({{"xyz_usfx.xml", wholeBible()},
                                                  {"BookNames.xml", "<BookNames/>"},
                                                  {"copr.htm", notice}}));
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.source, "xyz_usfx.xml");
        QCOMPARE(read.verses, 3);
        QCOMPARE(read.notice, QStringLiteral("Test Bible\nCopyright © 2020 Test Press\nCC BY & free, café — ok"));
    }

    void keepsOnlyThe66Books()
    {
        const BibleFile read = readBibleFile(file(usfx("<book id=\"FRT\"><p>A preface.</p></book>"
                                                       // Greek Esther has letters for verse numbers.
                                                       "<book id=\"ESG\"><c id=\"A\"/><v id=\"x\"/>Left out.<ve/></book>"
                                                       + book("JHN", {"Kept."}))));
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.books, 1);
        QCOMPARE(read.text.verses.size(), 1);
        QCOMPARE(read.text.verses.first().book, "JHN");
    }

    void countsOnlyVersesWithText()
    {
        const BibleFile read = readBibleFile(file(usfx("<book id=\"PSA\"><c id=\"3\"/><d>A title.</d><v id=\"1\"/>One.<ve/>"
                                                       "<v id=\"3\"/>Three.<ve/></book>")));
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.verses, 2);
    }

    // Some translations split a verse in two parts, "5a" and "5b".
    void joinsAVersesLetteredParts()
    {
        const BibleFile read = readBibleFile(file(usfx("<book id=\"GEN\"><c id=\"1\"/><v id=\"1\"/>One.<ve/>"
                                                       "<v id=\"2a\"/>First,<ve/><v id=\"2b\"/>second.<ve/></book>")));
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.text.verses.size(), 2);
        QCOMPARE(read.text.verses.last().verse, 2);
        QCOMPARE(read.text.verses.last().text, "First, second.");
    }

    void refusesWhatIsntAUsfxBible_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QString>("says");
        QTest::newRow("missing") << m_dir.filePath(QStringLiteral("nothing.xml")) << "can't be read";
        QTest::newRow("empty") << file("") << "isn't a USFX Bible";
        QTest::newRow("not XML") << file("Just some text.") << "isn't a USFX Bible";
        QTest::newRow("another XML format") << file("<osis><osisText/></osis>") << "isn't a USFX Bible";
        QTest::newRow("a picture named .zip") << file("\x89PNG\r\n", QStringLiteral("a_usfx.zip")) << "isn't a USFX Bible";
        QTest::newRow("no books of the 66") << file(usfx(book("TOB", {"One."}))) << "none of the Bible's 66 books";
        QTest::newRow("a book with no verses") << file(usfx("<book id=\"GEN\"><c id=\"1\"/></book>"))
                                               << "none of the Bible's 66 books";
        QTest::newRow("only left-out verses") << file(usfx("<book id=\"GEN\"><c id=\"1\"/><v id=\"1\"/><ve/></book>"))
                                              << "none of the Bible's 66 books";
        QTest::newRow("cut off") << file(wholeBible().chopped(30)) << "isn't whole";
        QTest::newRow("not UTF-8") << file(usfx(book("GEN", {"caf\xE9 one."}))) << "isn't whole";
        QTest::newRow("a bad verse number") << file(usfx("<book id=\"GEN\"><c id=\"1\"/><v id=\"x\"/>A<ve/></book>"))
                                            << "GEN 1";
        QTest::newRow("a zip with no Bible") << zip({{"copr.htm", "<p>x</p>"}}) << "has no \"_usfx.xml\" file";
        QTest::newRow("a zip with two") << zip({{"a_usfx.xml", wholeBible()}, {"b_usfx.xml", wholeBible()}})
                                        << "more than one Bible";
    }

    void refusesWhatIsntAUsfxBible()
    {
        QFETCH(QString, path);
        QFETCH(QString, says);
        const BibleFile read = readBibleFile(path);
        QVERIFY(!read.ok());
        QVERIFY(!read.cancelled);
        QVERIFY2(read.error.contains(says), qPrintable(read.error));
        QVERIFY(read.text.verses.isEmpty());
    }

    void refusesADamagedZip()
    {
        const QString path = zip({{"a_usfx.xml", wholeBible()}});
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QByteArray bytes = f.readAll();
        const qsizetype data = syntheticdeck::headerOf(bytes, "a_usfx.xml", true) + zipformat::local::kSize + 10;
        for (qsizetype i = data; i < data + 20; ++i)
            bytes[i] = char(0xff);
        QVERIFY(f.seek(0));
        QCOMPARE(f.write(bytes), bytes.size());
        f.close();
        const BibleFile read = readBibleFile(path);
        QVERIFY2(read.error.contains(QLatin1String("damaged")), qPrintable(read.error));
    }

    // Finder's zips hold a second file for each file.
    void ignoresFindersExtraFiles()
    {
        const BibleFile read = readBibleFile(zip({{"a/a_usfx.xml", wholeBible()}, {"__MACOSX/a/._a_usfx.xml", "junk"}}));
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.source, "a_usfx.xml");
    }

    void writesNothingForANameThatLeavesTheFolder()
    {
        const QString path = zip({{"../../escaped_usfx.xml", wholeBible()}});
        const QStringList before = QDir(m_dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
        const BibleFile read = readBibleFile(path);
        QVERIFY2(read.ok(), qPrintable(read.error));
        QCOMPARE(read.source, "escaped_usfx.xml");
        QCOMPARE(QDir(m_dir.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), before);
        QVERIFY(!QFileInfo::exists(m_dir.filePath(QStringLiteral("../../escaped_usfx.xml"))));
    }

    void refusesEntities()
    {
        const BibleFile read = readBibleFile(file("<!DOCTYPE usfx [<!ENTITY a \"aaaaaaaaaa\"><!ENTITY b \"&a;&a;&a;\">]>"
                                                  "<usfx>" + book("GEN", {"&b;"}) + "</usfx>"));
        QVERIFY2(read.error.contains(QLatin1String("DTD")), qPrintable(read.error));
    }

    void refusesAFileOverALimit_data()
    {
        QTest::addColumn<QByteArray>("xml");
        QTest::addColumn<QString>("says");
        QTest::addColumn<BibleFileLimits>("limits");
        const BibleFileLimits small{2000, 10, 100};
        QTest::newRow("size") << usfx(book("GEN", {QByteArray(3000, 'a')})) << "too large" << small;
        QTest::newRow("verses") << usfx(book("GEN", QList<QByteArray>(11, "a"))) << "more than 10 verses" << small;
        QTest::newRow("a verse's length") << usfx(book("GEN", {QByteArray(101, 'a')})) << "GEN 1:1" << small;
        // Repeats of the same verse are joined into one.
        QByteArray again;
        for (int i = 0; i < 30; ++i)
            again += "<v id=\"1\"/>aaaaa<ve/>";
        QTest::newRow("a joined verse's length") << usfx("<book id=\"GEN\"><c id=\"1\"/>" + again + "</book>") << "GEN 1:1" << small;
        // Tags with no words in them.
        QTest::newRow("a joined verse's markup")
            << usfx("<book id=\"GEN\"><c id=\"1\"/>" + QByteArray("<v id=\"1\"/><wj><add/></wj>").repeated(300) + "</book>")
            << "GEN 1:1" << BibleFileLimits{20'000, 10, 100};
        // The verses between the two would be filled in as left out.
        QTest::newRow("a gap") << usfx("<book id=\"GEN\"><c id=\"1\"/><v id=\"1\"/>a<ve/><v id=\"900\"/>b<ve/></book>")
                               << "more than 10 verses" << small;
        QTest::newRow("a verse number") << usfx("<book id=\"GEN\"><c id=\"1\"/><v id=\"1-2000000000\"/>a<ve/></book>")
                                        << "a verse number" << small;
        QTest::newRow("nesting") << usfx("<book id=\"GEN\"><c id=\"1\"/><v id=\"1\"/>" + QByteArray("<wj>").repeated(150)
                                         + "a" + QByteArray("</wj>").repeated(150) + "<ve/></book>")
                                 << "too many elements inside each other" << small;
        const QByteArray nested = QByteArray("<a>").repeated(150) + QByteArray("</a>").repeated(150);
        QTest::newRow("nesting in a footnote") << usfx("<book id=\"GEN\"><c id=\"1\"/><v id=\"1\"/>a<f>" + nested + "</f><ve/></book>")
                                               << "too many elements inside each other" << small;
        QTest::newRow("nesting in a skipped book") << usfx("<book id=\"TOB\">" + nested + "</book>" + book("GEN", {"a"}))
                                                   << "too many elements inside each other" << small;
    }

    void refusesAFileOverALimit()
    {
        QFETCH(QByteArray, xml);
        QFETCH(QString, says);
        QFETCH(BibleFileLimits, limits);
        for (const QString &path : {file(xml), zip({{"a_usfx.xml", xml}})}) {
            const BibleFile read = readBibleFile(path, nullptr, limits);
            QVERIFY2(read.error.contains(says), qPrintable(read.error));
            QVERIFY(read.text.verses.isEmpty());
        }
    }

    void stopsWhenAsked()
    {
        const std::atomic_bool stop = true;
        for (const QString &path : {file(wholeBible()), zip({{"a_usfx.xml", wholeBible()}})}) {
            const BibleFile read = readBibleFile(path, &stop);
            QVERIFY(read.cancelled);
            QVERIFY(!read.ok());
            QVERIFY(read.text.verses.isEmpty());
        }
    }

    void stopsInsideASkippedBook()
    {
        std::atomic_bool stop = false;
        LongSkippedBook book(&stop);
        QVERIFY(!importUsfx(book, {.canonOnly = true, .stop = &stop}).ok());
        QVERIFY2(book.reads < 20, qPrintable(QString::number(book.reads)));
    }
};

QTEST_GUILESS_MAIN(BibleFileTest)
#include "tst_biblefile.moc"
