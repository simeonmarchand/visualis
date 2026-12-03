#include "scripture/bundledsource.h"
#include "scripture/usfx.h"

#include <QBuffer>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

// A tiny synthetic Bible in eBible.org's USFX layout. The words are made up; the structure
// copies what the real files do (spike P5 findings 3, 4, 6, 7).
QByteArray fixture()
{
    QFile f(QStringLiteral(FIXTURES_DIR "/scripture/tiny_usfx.xml"));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

UsfxImport importText(const QByteArray &xml)
{
    QBuffer buffer;
    buffer.setData(xml);
    buffer.open(QIODevice::ReadOnly);
    return importUsfx(buffer);
}

UsfxVerse V(const char *book, int c, int v, int ve, bool paragraph, const QString &text, const QString &markup)
{
    return UsfxVerse{QString::fromLatin1(book), c, v, ve, paragraph, text, markup};
}

VerseRange R(const char *book, int sc, std::optional<int> sv, int ec, std::optional<int> ev)
{
    return VerseRange{QString::fromLatin1(book), sc, sv, ec, ev};
}

BundledTranslation translation(const QString &abbrev)
{
    return {abbrev, QStringLiteral("Test Bible"), QStringLiteral("public_domain"), abbrev, QString(),
            QStringLiteral("test_usfx.xml")};
}

// Verse numbers as "c:v", "c:v-e" for merged verses, with "?" after a missing verse.
QStringList numbers(const Passage &p)
{
    QStringList out;
    for (const Verse &v : p.verses) {
        QString n = QStringLiteral("%1:%2").arg(v.chapter).arg(v.verse);
        if (v.verseEnd > v.verse)
            n += QStringLiteral("-%1").arg(v.verseEnd);
        if (v.missing)
            n += QLatin1Char('?');
        out << n;
    }
    return out;
}

} // namespace

class BiblesTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_path;

    // Writes the fixture as `abbrevs` into a fresh database and returns its path.
    QString buildDatabase(const QStringList &abbrevs, const QString &name = QStringLiteral("bibles.sqlite"))
    {
        const QString path = m_dir.filePath(name);
        QFile::remove(path);
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("build"));
            db.setDatabaseName(path);
            if (!db.open())
                return {};
            const UsfxImport imported = importText(fixture());
            for (const QString &abbrev : abbrevs) {
                const QString error = writeBundledTranslation(db, translation(abbrev), imported);
                if (!error.isEmpty()) {
                    qWarning() << error;
                    return {};
                }
            }
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("build"));
        return path;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_path = buildDatabase({QStringLiteral("TST")});
        QVERIFY(!m_path.isEmpty());
    }

    // --- the importer ---

    void importsTheFixture()
    {
        const UsfxImport imported = importText(fixture());
        QVERIFY2(imported.ok(), qPrintable(imported.error));
        const QList<UsfxVerse> expected{
            V("PSA", 1, 0, 0, false, "A song for the Keeper.", "A song for <sc>the Keeper</sc>."),
            V("PSA", 1, 1, 1, false, "First line, second line.", "First line,<br>second line."),
            V("PSA", 1, 2, 2, false, "Only line.", "Only line."),
            V("PSA", 2, 1, 1, true, "Chapter two begins.", "Chapter two begins."),
            V("PSA", 2, 2, 2, false, "Then more words & so on.", "Then <i>more</i> words &amp; so on."),
            V("ACT", 8, 36, 36, true, "A verse.", "A verse."),
            V("ACT", 8, 37, 37, false, "", ""),
            V("ACT", 8, 38, 38, true, "Then words of red said he.", "Then <wj>words <i>of</i> red</wj> said he."),
            V("ACT", 8, 39, 39, false, "Spoken across", "<wj>Spoken across</wj>"),
            V("ACT", 8, 40, 40, false, "two verses.", "<wj>two verses.</wj>"),
            V("ACT", 9, 1, 2, true, "Two verses merged into one.", "Two verses merged into one."),
            V("ACT", 9, 3, 3, false, "Last <one>.", "Last &lt;one&gt;."),
            V("ACT", 9, 4, 4, false, "", ""),
            V("ACT", 9, 5, 5, false, "After a verse with no marker at all (BSB Acts 8:37).", "After a verse with no marker at all (BSB Acts 8:37)."),
        };
        QCOMPARE(imported.verses.size(), expected.size());
        for (qsizetype i = 0; i < expected.size(); ++i) {
            const UsfxVerse &got = imported.verses[i];
            const UsfxVerse &want = expected[i];
            const QByteArray where = QStringLiteral("%1 %2:%3").arg(want.book).arg(want.chapter).arg(want.verse).toUtf8();
            QVERIFY2(got.book == want.book && got.chapter == want.chapter && got.verse == want.verse, where);
            QVERIFY2(got.verseEnd == want.verseEnd, where);
            QVERIFY2(got.paragraph == want.paragraph, where);
            QCOMPARE(got.text, want.text);
            QCOMPARE(got.markup, want.markup);
        }
        QVERIFY(imported.droppedPieces > 0);   // the preface and the "r" paragraph
    }

    void reportsMalformedXml()
    {
        const UsfxImport imported = importText("<usfx><book id=\"GEN\"><c id=\"1\"/><v id=\"1\"/>Text");
        QVERIFY(!imported.ok());
        QVERIFY(imported.verses.isEmpty());
    }

    void reportsABadVerseNumber()
    {
        const UsfxImport imported = importText("<usfx><book id=\"GEN\"><c id=\"1\"/><v id=\"x\"/>Text<ve/></book></usfx>");
        QVERIFY(!imported.ok());
        QVERIFY2(imported.error.contains(QLatin1String("GEN 1")), qPrintable(imported.error));
    }

    void readsAnEmptyFile()
    {
        const UsfxImport imported = importText("<usfx></usfx>");
        QVERIFY(imported.ok());
        QVERIFY(imported.verses.isEmpty());
    }

    // --- writing the database ---

    void refusesATranslationWithoutALicenseBasis()
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("nobasis"));
        db.setDatabaseName(m_dir.filePath(QStringLiteral("nobasis.sqlite")));
        QVERIFY(db.open());
        BundledTranslation t = translation(QStringLiteral("TST"));
        t.licenseBasis.clear();
        QVERIFY(!writeBundledTranslation(db, t, importText(fixture())).isEmpty());
        db.close();
        db = {};
        QSqlDatabase::removeDatabase(QStringLiteral("nobasis"));
    }

    void rewritingATranslationReplacesIt()
    {
        const QString path = buildDatabase({QStringLiteral("TST"), QStringLiteral("TST")}, QStringLiteral("twice.sqlite"));
        QVERIFY(!path.isEmpty());
        BundledSource source(path);
        QCOMPARE(source.translations().size(), 1);
        const PassageResult r = source.verses(QStringLiteral("TST"), {R("PSA", 1, 2, 1, 2)});
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.passage.verses.size(), 1);
    }

    // --- BundledSource ---

    void listsItsTranslations()
    {
        const QString path = buildDatabase({QStringLiteral("AAA"), QStringLiteral("BBB")}, QStringLiteral("two.sqlite"));
        BundledSource source(path);
        QVERIFY2(source.openError().isEmpty(), qPrintable(source.openError()));
        const QList<BundledTranslation> list = source.translations();
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0], translation(QStringLiteral("AAA")));
        QCOMPARE(list[1].abbrev, QStringLiteral("BBB"));
    }

    void resolvesVerses_data()
    {
        QTest::addColumn<QList<VerseRange>>("ranges");
        QTest::addColumn<QStringList>("expected");

        QTest::newRow("one verse") << QList{R("PSA", 1, 2, 1, 2)} << QStringList{"1:2"};
        QTest::newRow("whole psalm, with its title") << QList{R("PSA", 1, {}, 1, {})} << QStringList{"1:0", "1:1", "1:2"};
        QTest::newRow("from verse 1, with the title") << QList{R("PSA", 1, 1, 1, 1)} << QStringList{"1:0", "1:1"};
        QTest::newRow("across chapters") << QList{R("PSA", 1, 2, 2, 1)} << QStringList{"1:2", "2:1"};
        QTest::newRow("a missing verse stays in place")
            << QList{R("ACT", 8, 36, 8, 38)} << QStringList{"8:36", "8:37?", "8:38"};
        QTest::newRow("across chapters into a merged verse")
            << QList{R("ACT", 8, 40, 9, 1)} << QStringList{"8:40", "9:1-2"};
        QTest::newRow("inside a merged verse") << QList{R("ACT", 9, 2, 9, 2)} << QStringList{"9:1-2"};
        QTest::newRow("whole chapters") << QList{R("ACT", 8, {}, 9, {})}
                                        << QStringList{"8:36", "8:37?", "8:38", "8:39", "8:40", "9:1-2", "9:3", "9:4?", "9:5"};
        QTest::newRow("several ranges, in order")
            << QList{R("ACT", 9, 3, 9, 3), R("PSA", 2, 2, 2, 2)} << QStringList{"9:3", "2:2"};
    }

    void resolvesVerses()
    {
        QFETCH(QList<VerseRange>, ranges);
        QFETCH(QStringList, expected);
        BundledSource source(m_path);
        const PassageResult r = source.verses(QStringLiteral("TST"), ranges);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(numbers(r.passage), expected);
        QCOMPARE(r.passage.translation, QStringLiteral("TST"));
        QCOMPARE(r.passage.ranges, ranges);
    }

    void returnsTextAndMarkup()
    {
        BundledSource source(m_path);
        const PassageResult r = source.verses(QStringLiteral("TST"), {R("ACT", 8, 37, 8, 38)});
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.passage.verses.size(), 2);
        const Verse &missing = r.passage.verses[0];
        QVERIFY(missing.missing);
        QVERIFY(missing.text.isEmpty());
        const Verse &v = r.passage.verses[1];
        QCOMPARE(v.book, QStringLiteral("ACT"));
        QVERIFY(v.paragraph);
        QVERIFY(!v.missing);
        QCOMPARE(v.text, QStringLiteral("Then words of red said he."));
        QCOMPARE(v.markup, QStringLiteral("Then <wj>words <i>of</i> red</wj> said he."));
    }

    void reportsWhatTheTranslationLacks_data()
    {
        QTest::addColumn<QString>("translation");
        QTest::addColumn<QList<VerseRange>>("ranges");
        QTest::addColumn<QString>("error");

        QTest::newRow("no such translation") << "XYZ" << QList{R("PSA", 1, 1, 1, 1)}
                                             << "There's no bundled translation 'XYZ'.";
        QTest::newRow("no such book") << "TST" << QList{R("JHN", 3, 16, 3, 16)} << "TST doesn't have John.";
        QTest::newRow("chapter past the end") << "TST" << QList{R("PSA", 3, {}, 3, {})}
                                              << "Psalms has 2 chapters in TST, not 3.";
        QTest::newRow("end chapter past the end") << "TST" << QList{R("PSA", 1, 1, 4, 1)}
                                                  << "Psalms has 2 chapters in TST, not 4.";
        QTest::newRow("verse past the end") << "TST" << QList{R("PSA", 1, 1, 1, 5)}
                                            << "Psalm 1 has 2 verses in TST, not 5.";
        QTest::newRow("start verse past the end") << "TST" << QList{R("ACT", 9, 6, 9, 6)}
                                                  << "Acts 9 has 5 verses in TST, not 6.";
        QTest::newRow("a chapter the data starts after") << "TST" << QList{R("ACT", 7, 1, 7, 1)}
                                                         << "TST doesn't have Acts 7.";
        QTest::newRow("verse zero") << "TST" << QList{R("PSA", 1, 0, 1, 1)}
                                    << "Psalm 1 has 2 verses in TST, not 0.";
        QTest::newRow("the second range is checked too")
            << "TST" << QList{R("PSA", 1, 1, 1, 1), R("PSA", 2, 9, 2, 9)} << "Psalm 2 has 2 verses in TST, not 9.";
    }

    void reportsWhatTheTranslationLacks()
    {
        QFETCH(QString, translation);
        QFETCH(QList<VerseRange>, ranges);
        QFETCH(QString, error);
        BundledSource source(m_path);
        const PassageResult r = source.verses(translation, ranges);
        QCOMPARE(r.error, error);
        QVERIFY(r.passage.verses.isEmpty());
    }

    void reportsAMissingDatabase()
    {
        BundledSource source(m_dir.filePath(QStringLiteral("absent.sqlite")));
        QVERIFY(!source.openError().isEmpty());
        QVERIFY(source.translations().isEmpty());
        const PassageResult r = source.verses(QStringLiteral("TST"), {R("PSA", 1, 1, 1, 1)});
        QCOMPARE(r.error, source.openError());
        QVERIFY(!QFile::exists(m_dir.filePath(QStringLiteral("absent.sqlite"))));   // opening doesn't create it
    }

    void reportsAFileThatIsNotABiblesDatabase()
    {
        const QString path = m_dir.filePath(QStringLiteral("junk.sqlite"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not a database");
        f.close();
        BundledSource source(path);
        QVERIFY(!source.openError().isEmpty());
    }
};

QTEST_GUILESS_MAIN(BiblesTest)
#include "tst_bibles.moc"
