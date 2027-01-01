#include "scripture/apibibletext.h"
#include "scripture/bundledsource.h"
#include "scripture/usfx.h"
#include "testbibles.h"

#include <QBuffer>
#include <QSqlDatabase>
#include <QSqlQuery>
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

// Each found verse as "JHN 3:16", or "ACT 9:1-2" for a merged verse.
QStringList found(const VerseMatches &m)
{
    QStringList out;
    for (const Verse &v : m.verses) {
        QString n = QStringLiteral("%1 %2:%3").arg(v.book).arg(v.chapter).arg(v.verse);
        if (v.verseEnd > v.verse)
            n += QStringLiteral("-%1").arg(v.verseEnd);
        out << n;
    }
    return out;
}

// Verses for full-text find: the words are made up or plain English, not any translation's.
UsfxImport findable()
{
    UsfxImport b;
    b.verses = {
        V("GEN", 1, 1, 1, true, QStringLiteral("In the start the maker made the hills."), {}),
        // The same words as John 3:16, scattered, in a verse that comes before it in Bible order
        // and that bm25, being shorter, would also rank first.
        V("GEN", 1, 2, 2, true, QStringLiteral("Loved so, the maker."), {}),
        V("JHN", 3, 16, 16, true, QStringLiteral("For the maker so loved the people that he gave."), {}),
        V("ACT", 9, 1, 2, true, QStringLiteral("Two verses merged, and Jésus spoke."), {}),
    };
    return b;
}

// `imported`'s chapters as if API.Bible had sent them (#208). Any other chapter that `ranges` name is one that
// `imported` doesn't have.
FetchedChapters fetched(const UsfxImport &imported, const QList<VerseRange> &ranges)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    FetchedChapters out;
    for (const UsfxVerse &v : imported.verses) {
        FetchedChapter &chapter = out[{QStringLiteral("id"), v.book, v.chapter}];
        chapter.fetchedAt = now;
        chapter.verses << Verse{v.book, v.chapter, v.verse, v.verseEnd, v.paragraph, v.text, v.markup,
                                v.verse > 0 && v.text.isEmpty()};
    }
    for (const auto &[book, chapter] : chaptersIn(ranges))
        if (const ChapterId id{QStringLiteral("id"), book, chapter}; !out.contains(id))
            out.insert(id, {now, true, {}});
    return out;
}

PassageResult fetchedVerses(const UsfxImport &imported, const QList<VerseRange> &ranges)
{
    return fetchedVerses(fetched(imported, ranges), {QStringLiteral("TST"), QStringLiteral("id")}, ranges,
                         QDateTime::currentDateTimeUtc());
}

} // namespace

class BiblesTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    QString m_path;
    QString m_findPath;   // findable() as TST

    // Writes the fixture as `abbrevs` into a fresh database and returns its path.
    QString buildDatabase(const QStringList &abbrevs, const QString &name = QStringLiteral("bibles.sqlite"))
    {
        const UsfxImport imported = importText(fixture());
        QList<std::pair<QString, UsfxImport>> bibles;
        for (const QString &abbrev : abbrevs)
            bibles.append({abbrev, imported});
        return writeDatabase(bibles, name);
    }

    // Writes each {abbrev, verses} in turn into a fresh database and returns its path.
    QString writeDatabase(const QList<std::pair<QString, UsfxImport>> &bibles, const QString &name)
    {
        const QString path = m_dir.filePath(name);
        return writeTestBibles(path, bibles).isEmpty() ? path : QString();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        m_path = buildDatabase({QStringLiteral("TST")});
        QVERIFY(!m_path.isEmpty());
        m_findPath = writeDatabase({{QStringLiteral("TST"), findable()}}, QStringLiteral("find.sqlite"));
        QVERIFY(!m_findPath.isEmpty());
    }

    // A query FTS5 refuses finds nothing, like a query that matches nothing: fail the test.
    void init()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral("couldn't search")));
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
        BundledTranslation t = testTranslation(QStringLiteral("TST"));
        t.licenseBasis.clear();
        QVERIFY(!writeBundledTranslation(db, t, importText(fixture())).isEmpty());
        db.close();
        db = {};
        QSqlDatabase::removeDatabase(QStringLiteral("nobasis"));
    }

    // #245: a test build that fails part-way leaves no connection behind to collide with the next.
    void aFailedTestBuildLeavesNoConnection()
    {
        const UsfxImport broken = importText("<usfx><book");
        QVERIFY(!broken.ok());
        QTest::failOnWarning(QRegularExpression(QStringLiteral("duplicate connection")));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("Premature end of document")));
        QVERIFY(!writeTestBibles(m_dir.filePath(QStringLiteral("failed.sqlite")), {{QStringLiteral("TST"), broken}}).isEmpty());
        QCOMPARE(writeTestBibles(m_dir.filePath(QStringLiteral("after.sqlite")), {{QStringLiteral("TST"), importText(fixture())}}),
                 QString());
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
        QCOMPARE(source.findVerses(QStringLiteral("TST"), QStringLiteral("only line"), 10).total, 1);
    }

    // --- BundledSource ---

    void listsItsTranslations()
    {
        const QString path = buildDatabase({QStringLiteral("AAA"), QStringLiteral("BBB")}, QStringLiteral("two.sqlite"));
        BundledSource source(path);
        QVERIFY2(source.openError().isEmpty(), qPrintable(source.openError()));
        const QList<BundledTranslation> list = source.translations();
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0], testTranslation(QStringLiteral("AAA")));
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
        // #340: only the end verse stops at the chapter's last verse.
        QTest::newRow("an end verse past the end stops at the last verse")
            << QList{R("PSA", 1, 1, 1, 5)} << QStringList{"1:0", "1:1", "1:2"};
        QTest::newRow("an end verse past the end of the end chapter")
            << QList{R("PSA", 1, 2, 2, 9)} << QStringList{"1:2", "2:1", "2:2"};
        // The ranges show as written (#307), so the verses that both ranges name appear twice.
        QTest::newRow("overlapping ranges, as written")
            << QList{R("ACT", 8, 38, 8, 39), R("ACT", 8, 39, 8, 40)} << QStringList{"8:38", "8:39", "8:39", "8:40"};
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
        // API.Bible's text follows the same rules (#208).
        const PassageResult f = fetchedVerses(importText(fixture()), ranges);
        QVERIFY2(f.ok(), qPrintable(f.error));
        QCOMPARE(f.passage.verses, r.passage.verses);
        QCOMPARE(f.passage.translation, r.passage.translation);
        QCOMPARE(f.passage.ranges, r.passage.ranges);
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

    // #340: each translation stops at its own last verse. 3 John 1 has 15 verses in modern
    // translations and 14 in the KJV.
    void anEndVersePastTheEndStopsAtEachTranslationsLastVerse()
    {
        const QByteArray longer = "<usfx><book id=\"3JN\"><c id=\"1\"/><v id=\"1\"/>One<ve/><v id=\"2\"/>Two<ve/>"
                                  "<v id=\"3\"/>Three<ve/></book></usfx>";
        const QByteArray shorter = "<usfx><book id=\"3JN\"><c id=\"1\"/><v id=\"1\"/>One<ve/><v id=\"2\"/>Two<ve/>"
                                   "</book></usfx>";
        const QString path = writeDatabase({{QStringLiteral("LNG"), importText(longer)},
                                            {QStringLiteral("SHT"), importText(shorter)}},
                                           QStringLiteral("lengths.sqlite"));
        QVERIFY(!path.isEmpty());
        BundledSource source(path);
        const QList<VerseRange> ranges{R("3JN", 1, 2, 1, 15)};
        const PassageResult inLonger = source.verses(QStringLiteral("LNG"), ranges);
        QVERIFY2(inLonger.ok(), qPrintable(inLonger.error));
        QCOMPARE(numbers(inLonger.passage), (QStringList{"1:2", "1:3"}));
        const PassageResult inShorter = source.verses(QStringLiteral("SHT"), ranges);
        QVERIFY2(inShorter.ok(), qPrintable(inShorter.error));
        QCOMPARE(numbers(inShorter.passage), QStringList{"1:2"});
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
        QTest::newRow("start verse past the end, end verse too") << "TST" << QList{R("PSA", 1, 3, 1, 5)}
                                                                 << "Psalm 1 has 2 verses in TST, not 3.";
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
        if (translation != "TST")
            return;
        // API.Bible can't say how many chapters a book has, so the app knows only whether a chapter is there (#208).
        const PassageResult f = fetchedVerses(importText(fixture()), ranges);
        const QString noChapters = error.contains("chapters in") || error.contains("have John") ? "TST doesn't have " : error;
        QVERIFY2(f.error.startsWith(noChapters), qPrintable(f.error));
        QVERIFY(f.passage.verses.isEmpty());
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

    // --- full-text find ---

    void findsAVerseByAWordInIt()
    {
        BundledSource source(m_findPath);
        const VerseMatches m = source.findVerses(QStringLiteral("TST"), QStringLiteral("hills"), 10);
        QCOMPARE(found(m), QStringList{QStringLiteral("GEN 1:1")});
        QCOMPARE(m.verses[0].text, QStringLiteral("In the start the maker made the hills."));
        QCOMPARE(m.total, 1);
    }

    void findsTheWordsAsAPhraseFirst()
    {
        BundledSource source(m_findPath);
        const VerseMatches m = source.findVerses(QStringLiteral("TST"), QStringLiteral("maker so loved"), 10);
        QCOMPARE(found(m), (QStringList{QStringLiteral("JHN 3:16"), QStringLiteral("GEN 1:2")}));
        QCOMPARE(m.total, 2);
    }

    // Not by relevance: a short verse with a word once isn't a better match than a long one.
    void findsInBibleOrderAfterThePhrase()
    {
        BundledSource source(m_findPath);
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("maker"), 10)),
                 (QStringList{QStringLiteral("GEN 1:1"), QStringLiteral("GEN 1:2"), QStringLiteral("JHN 3:16")}));
    }

    // So results keep up with typing; a whole word typed earlier is meant whole.
    void matchesTheLastWordAsItsStart()
    {
        BundledSource source(m_findPath);
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("maker so lov"), 10)),
                 (QStringList{QStringLiteral("JHN 3:16"), QStringLiteral("GEN 1:2")}));
        // A space or punctuation after the last word says it's finished.
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("maker so loved "), 10)),
                 (QStringList{QStringLiteral("JHN 3:16"), QStringLiteral("GEN 1:2")}));
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("maker so lov "), 10)), QStringList());
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("maker so lov."), 10)), QStringList());
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("mak so loved"), 10)), QStringList());
    }

    void ignoresCaseAndAccents()
    {
        BundledSource source(m_findPath);
        const QStringList merged{QStringLiteral("ACT 9:1-2")};
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("JESUS SPOKE"), 10)), merged);
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("jésus"), 10)), merged);
        // As some keyboards and pastes send it: e and a combining acute accent.
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("je\u0301sus"), 10)), merged);
    }

    // The operator types words, not FTS5 queries: quotes, operators and stray punctuation are
    // never an error.
    void readsTheQueryAsPlainWords_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("expected");
        const QStringList jhn{QStringLiteral("JHN 3:16")};
        QTest::newRow("quotes") << QStringLiteral("\"people that\" he") << jhn;
        QTest::newRow("unbalanced quote") << QStringLiteral("people \"that") << jhn;
        QTest::newRow("operator as a word") << QStringLiteral("merged AND") << QStringList{QStringLiteral("ACT 9:1-2")};
        QTest::newRow("NEAR") << QStringLiteral("NEAR(people that)") << QStringList();
        QTest::newRow("star and minus") << QStringLiteral("-people* that") << jhn;
        QTest::newRow("column filter") << QStringLiteral("text: people") << QStringList();
        QTest::newRow("punctuation only") << QStringLiteral("\"*:-()") << QStringList();
        QTest::newRow("empty") << QString() << QStringList();
    }

    void readsTheQueryAsPlainWords()
    {
        QFETCH(QString, text);
        QFETCH(QStringList, expected);
        BundledSource source(m_findPath);
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), text, 10)), expected);
    }

    void findsOnlyInTheTranslationAsked()
    {
        UsfxImport other;
        other.verses = {V("GEN", 1, 1, 1, true, QStringLiteral("At first the maker formed the mountains."), {})};
        const QString path = writeDatabase({{QStringLiteral("AAA"), findable()}, {QStringLiteral("BBB"), other}},
                                           QStringLiteral("find2.sqlite"));
        BundledSource source(path);
        QCOMPARE(found(source.findVerses(QStringLiteral("AAA"), QStringLiteral("mountains"), 10)), QStringList());
        QCOMPARE(found(source.findVerses(QStringLiteral("BBB"), QStringLiteral("maker"), 10)),
                 QStringList{QStringLiteral("GEN 1:1")});
        QCOMPARE(source.findVerses(QStringLiteral("ZZZ"), QStringLiteral("maker"), 10).total, 0);
    }

    void stopsAtTheLimitButCountsEveryMatch()
    {
        BundledSource source(m_findPath);
        const VerseMatches m = source.findVerses(QStringLiteral("TST"), QStringLiteral("the maker"), 1);
        QCOMPARE(m.verses.size(), 1);
        QCOMPARE(m.total, 3);
    }

    // A psalm title (verse 0) isn't a verse to add as a reading; its psalm's verses are.
    void leavesOutPsalmTitles()
    {
        BundledSource source(m_path);
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("keeper"), 10)), QStringList());
        QCOMPARE(found(source.findVerses(QStringLiteral("TST"), QStringLiteral("second line"), 10)),
                 QStringList{QStringLiteral("PSA 1:1")});
    }

    // A bibles.sqlite built before full-text find still reads verses; find finds nothing and
    // says why once in the log, not to the operator.
    void findsNothingInADatabaseWithoutTheIndex()
    {
        const QString path = buildDatabase({QStringLiteral("TST")}, QStringLiteral("old.sqlite"));
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("old"));
            db.setDatabaseName(path);
            QVERIFY(db.open());
            QVERIFY(QSqlQuery(db).exec(QStringLiteral("DROP TABLE verse_text")));
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("old"));

        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("can't search the Bibles in")));
        BundledSource source(path);
        QTest::failOnWarning(QRegularExpression(QStringLiteral("can't search")));   // once, when it opened
        QVERIFY2(source.openError().isEmpty(), qPrintable(source.openError()));
        QVERIFY(source.verses(QStringLiteral("TST"), {R("PSA", 1, 2, 1, 2)}).ok());
        QCOMPARE(source.findVerses(QStringLiteral("TST"), QStringLiteral("only line"), 10).total, 0);
    }

    // The measurements in docs/benchmarks/2026-12-08-bible-full-text.md. Needs the real
    // bibles.sqlite, which tests don't ship: VISUALIS_BIBLES_DB=<path> runs it.
    void timesFindingInTheBundledBibles()
    {
        const QString path = qEnvironmentVariable("VISUALIS_BIBLES_DB");
        if (path.isEmpty())
            QSKIP("Set VISUALIS_BIBLES_DB to a built bibles.sqlite to time full-text find.");
        BundledSource source(path);
        QVERIFY2(source.openError().isEmpty(), qPrintable(source.openError()));
        const QStringList queries{QStringLiteral("the"), QStringLiteral("for god so loved"),
                                  QStringLiteral("for god so lov"), QStringLiteral("l"),
                                  QStringLiteral("mephibosheth"), QStringLiteral("and the lord said unto moses"),
                                  // Two common words, the slowest a typed query gets (#239).
                                  QStringLiteral("and the"), QStringLiteral("and the "), QStringLiteral("of the")};
        for (const QString &query : queries) {
            QList<qint64> times;
            VerseMatches m;
            for (int run = 0; run < 8; ++run) {
                QElapsedTimer t;
                t.start();
                m = source.findVerses(QStringLiteral("KJV"), query, 50);
                times << t.nsecsElapsed();
            }
            times.removeFirst();   // the warm-up, leaving 7
            std::sort(times.begin(), times.end());
            qInfo().noquote() << QStringLiteral("%1: %2 matches, median %3 ms, best %4 ms, first %5")
                                     .arg(query).arg(m.total).arg(times[times.size() / 2] / 1e6, 0, 'f', 1)
                                     .arg(times.first() / 1e6, 0, 'f', 1)
                                     .arg(m.verses.isEmpty() ? QString() : found(m).first());
            QVERIFY(m.total > 0);
        }
    }

    void findsNothingWithoutADatabase()
    {
        BundledSource source(m_dir.filePath(QStringLiteral("absent.sqlite")));
        QCOMPARE(source.findVerses(QStringLiteral("TST"), QStringLiteral("line"), 10).total, 0);
    }
};

QTEST_GUILESS_MAIN(BiblesTest)
#include "tst_bibles.moc"
