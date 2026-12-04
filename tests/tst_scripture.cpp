#include "scripture/expansion.h"
#include "scripture/passage.h"
#include "scripture/reference.h"
#include "song/songlimits.h"

#include <QtTest>

using namespace visualis;

namespace {

const std::nullopt_t whole = std::nullopt;   // no verse: the whole chapter

VerseRange R(const char *book, int sc, std::optional<int> sv, int ec, std::optional<int> ev)
{
    return VerseRange{QString::fromLatin1(book), sc, sv, ec, ev};
}

// Synthetic verses in John 3; the text is whatever a test needs to measure.
Verse V(int number, const QString &text, bool paragraph = false)
{
    return Verse{QStringLiteral("JHN"), 3, number, number, paragraph, text, text, false};
}

Verse missingVerse(int number)
{
    Verse verse = V(number, QString());
    verse.missing = true;
    return verse;
}

Passage passage(const QList<Verse> &verses)
{
    return Passage{QStringLiteral("KJV"), {}, verses};
}

// Five verses of four letters each: "1 xxxx" is six characters, so three fit in twenty.
QList<Verse> fiveVerses()
{
    QList<Verse> verses;
    for (int n = 1; n <= 5; ++n)
        verses << V(n, QStringLiteral("xxxx"));
    return verses;
}

// One line of twenty characters at size 0.1.
const BudgetTextMeasure oneLine(20, 1, 0.1);

// No shrinking: a slide holds what fits at maxSize.
SplitOptions noShrink()
{
    SplitOptions options;
    options.maxSize = 0.1;
    options.minSize = 0.1;
    return options;
}

QStringList slideTexts(const QList<PassageSlide> &slides)
{
    QStringList texts;
    for (const PassageSlide &slide : slides)
        texts << slide.text;
    return texts;
}

// A source that has whole passages, whatever the ranges (#205).
struct FakeSource : VerseSource {
    QHash<QString, QList<Verse>> passages;   // by translation
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override
    {
        if (!passages.contains(translation))
            return {{}, QStringLiteral("no such translation: %1").arg(translation)};
        return {Passage{translation, ranges, passages[translation]}, {}};
    }
};

// John 3:16–18, cut short (KJV, public domain).
QList<Verse> john3()
{
    return {Verse{"JHN", 3, 16, 16, false, "For God so loved", "For God so loved", false},
            Verse{"JHN", 3, 17, 17, false, "For God sent", "For God sent", false},
            Verse{"JHN", 3, 18, 18, true, "He that believeth on him is not Lord",
                  "He that believeth on him is not <sc>Lord</sc>", false}};
}

ServiceItem item(const QString &reference, const QUuid &id = QUuid::fromString(QStringLiteral("8d2b9c0e-6a1f-4e3b-9c7d-2f5e8a1b3c4d")))
{
    ServiceItem i;
    i.id = id;
    i.kind = ServiceItem::Kind::Scripture;
    i.title = reference;
    i.body = reference;
    return i;
}

// A source that gives only the verses each range names, and refuses a verse past the end of
// its chapter, as the bundled Bibles do (#209).
struct RangedSource : VerseSource {
    QHash<QString, QList<Verse>> bibles;   // by translation
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override
    {
        if (!bibles.contains(translation))
            return {{}, QStringLiteral("no such translation: %1").arg(translation)};
        const QList<Verse> &all = bibles[translation];
        PassageResult out{Passage{translation, ranges, {}}, {}};
        for (const VerseRange &r : ranges) {
            for (const auto &[c, v] : {std::pair{r.startChapter, r.startVerse}, std::pair{r.endChapter, r.endVerse}}) {
                int last = 0;
                for (const Verse &x : all)
                    if (x.book == r.book && x.chapter == c)
                        last = qMax(last, x.verseEnd);
                if (last == 0 || (v && *v > last))
                    return {{}, QStringLiteral("%1 %2 has %3 verses in %4").arg(r.book).arg(c).arg(last).arg(translation)};
            }
            for (const Verse &x : all) {
                const bool fromStart = x.chapter > r.startChapter
                    || (x.chapter == r.startChapter && x.verseEnd >= r.startVerse.value_or(0));
                const bool toEnd = x.chapter < r.endChapter
                    || (x.chapter == r.endChapter && x.verse <= r.endVerse.value_or(std::numeric_limits<int>::max()));
                if (x.book == r.book && fromStart && toEnd)
                    out.passage.verses << x;
            }
        }
        return out;
    }
};

Verse romans(int chapter, int verse, const QString &text)
{
    return Verse{QStringLiteral("ROM"), chapter, verse, verse, false, text, text, text.isEmpty()};
}

// Shaped like the bundled KJV: Romans 14 ends at 23, and the doxology is 16:25-27. The text
// is synthetic.
QList<Verse> romansStandard()
{
    return {romans(14, 22, "Std 14.22"), romans(14, 23, "Std 14.23"), romans(16, 24, "Std 16.24"),
            romans(16, 25, "Std doxology a"), romans(16, 26, "Std doxology b"), romans(16, 27, "Std doxology c")};
}

// Shaped like the bundled WEB (checked against eng-web_usfx.xml): the doxology is 14:24-26,
// and 16:25 is there with no text (only a footnote), so Romans 16 ends at 25 with a missing
// verse.
QList<Verse> romansMoved()
{
    return {romans(14, 22, "Web 14.22"), romans(14, 23, "Web 14.23"), romans(14, 24, "Web doxology a"),
            romans(14, 25, "Web doxology b"), romans(14, 26, "Web doxology c"), romans(16, 24, "Web 16.24"),
            romans(16, 25, "")};
}

// One translation shown with no fallback, for the multi-translation overload.
QList<ScriptureTranslation> only(const QString &abbrev)
{
    return {{abbrev, abbrev}};
}

ScriptureOptions sideBySideOptions()
{
    return scriptureOptions(builtInSideBySideScriptureTemplate());
}

// Two lines of twenty characters, with no shrinking.
const BudgetTextMeasure twoLines(20, 2, 0.1);
RegionStyle noShrinkStyle()
{
    RegionStyle s;
    s.maxSize = 0.1;
    s.minSize = 0.1;
    return s;
}

} // namespace

class ScriptureTest : public QObject
{
    Q_OBJECT

private slots:
    void findsReferences_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("reference");
        QTest::addColumn<QString>("book");

        QTest::newRow("bare") << "Acts 2:38" << "Acts 2:38" << "Acts";
        QTest::newRow("in a title (P3 finding 6)") << "Scripture Reading: Acts 2:38" << "Acts 2:38" << "Acts";
        QTest::newRow("range") << "Reading - Romans 8:28-39" << "Romans 8:28-39" << "Romans";
        QTest::newRow("en dash") << "Romans 8:28–39" << "Romans 8:28–39" << "Romans";
        QTest::newRow("across chapters") << "John 3:16-4:2" << "John 3:16-4:2" << "John";
        QTest::newRow("several parts") << "1 Cor 13:4-7; 14:1 (responsive)" << "1 Cor 13:4-7; 14:1" << "1 Corinthians";
        QTest::newRow("roman ordinal") << "Reading I Corinthians 13:4" << "I Corinthians 13:4" << "1 Corinthians";
        QTest::newRow("word ordinal") << "First John 1:9" << "First John 1:9" << "1 John";
        QTest::newRow("three-letter code") << "Sermon text: Rom 12:1-2" << "Rom 12:1-2" << "Romans";
        QTest::newRow("abbreviation with a stop") << "Matt. 5:1-12" << "Matt. 5:1-12" << "Matthew";
        QTest::newRow("whole psalm") << "Psalm 23" << "Psalm 23" << "Psalms";
        QTest::newRow("one-chapter book") << "Jude 3" << "Jude 3" << "Jude";
        QTest::newRow("short alias, whole title") << "Jn 3:16" << "Jn 3:16" << "John";
        QTest::newRow("multi-word name") << "Song of Songs 2:10" << "Song of Songs 2:10" << "Song of Solomon";
        QTest::newRow("verse letter") << "Mark 1:15a" << "Mark 1:15a" << "Mark";
        QTest::newRow("trailing stop") << "Hebrews 11:1." << "Hebrews 11:1" << "Hebrews";
        QTest::newRow("last psalm") << "Psalm 150" << "Psalm 150" << "Psalms";
        QTest::newRow("last verse of a one-chapter book") << "Jude 25" << "Jude 25" << "Jude";
        QTest::newRow("one-chapter book with chapter") << "Reading: Jude 1:24-25" << "Jude 1:24-25" << "Jude";
    }

    void findsReferences()
    {
        QFETCH(QString, text);
        QFETCH(QString, reference);
        QFETCH(QString, book);
        const std::optional<ScriptureMention> m = findScriptureReference(text);
        QVERIFY2(m, qPrintable(text));
        QCOMPARE(m->reference, reference);
        QCOMPARE(m->book, book);
        QCOMPARE(text.mid(m->start, m->reference.size()), reference);
    }

    void ignoresOtherTitles_data()
    {
        QTest::addColumn<QString>("text");
        QTest::newRow("welcome") << "Welcome";
        QTest::newRow("header") << "Pre-Service";
        QTest::newRow("a time") << "Service is 10:30";
        QTest::newRow("a time after a book name") << "Mark 10:30 am";
        QTest::newRow("chapter only, in a longer title") << "Psalm 23 Choir";
        QTest::newRow("a count") << "Announcements 5 min";
        QTest::newRow("not a book") << "Hymn 23";
        QTest::newRow("short alias in a longer title") << "Prayer: Is 5:1";
        QTest::newRow("book name with no numbers") << "Acts";
        QTest::newRow("empty") << "";
        QTest::newRow("number glued to a word") << "Rom8";
        QTest::newRow("chapter past the book's end") << "John 99:1";
        QTest::newRow("chapter zero") << "John 0:1";
        QTest::newRow("no such psalm") << "Psalm 151";
        QTest::newRow("1 John has 5 chapters, not John 6") << "1 John 6:1";
        QTest::newRow("one-chapter book, chapter 2") << "Jude 2:1";
        QTest::newRow("verse zero of a one-chapter book") << "Jude 0";
    }

    void ignoresOtherTitles()
    {
        QFETCH(QString, text);
        const std::optional<ScriptureMention> m = findScriptureReference(text);
        QVERIFY2(!m, qPrintable(m ? m->reference : QString()));
    }

    // The cases from spikes/scripture/test_refparse.py.
    void parsesReferences_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QList<VerseRange>>("expected");

        QTest::newRow("one verse") << "John 3:16" << QList{R("JHN", 3, 16, 3, 16)};
        QTest::newRow("verse range") << "Rom 8:28-39" << QList{R("ROM", 8, 28, 8, 39)};
        QTest::newRow("en dash") << "Rom 8:28–39" << QList{R("ROM", 8, 28, 8, 39)};
        QTest::newRow("'to'") << "Rom 8:28 to 39" << QList{R("ROM", 8, 28, 8, 39)};
        QTest::newRow("across chapters") << "John 3:16-4:2" << QList{R("JHN", 3, 16, 4, 2)};
        QTest::newRow("numbered book, across chapters") << "1 John 1:5–2:2" << QList{R("1JN", 1, 5, 2, 2)};
        QTest::newRow("whole chapter") << "Ps 23" << QList{R("PSA", 23, whole, 23, whole)};
        QTest::newRow("chapter range") << "Gen 1-2" << QList{R("GEN", 1, whole, 2, whole)};
        QTest::newRow("period as separator") << "John 3.16" << QList{R("JHN", 3, 16, 3, 16)};
        QTest::newRow("verse letter dropped") << "John 3:16a" << QList{R("JHN", 3, 16, 3, 16)};
        QTest::newRow("abbreviation with a stop") << "1 Cor. 13:4-7" << QList{R("1CO", 13, 4, 13, 7)};
        QTest::newRow("three-digit verse") << "Psalm 119:105" << QList{R("PSA", 119, 105, 119, 105)};
        QTest::newRow("loose spacing") << "  rom  8 : 28 - 39 " << QList{R("ROM", 8, 28, 8, 39)};
        QTest::newRow("non-breaking space") << "John\u00A03:16" << QList{R("JHN", 3, 16, 3, 16)};

        // After a comma a bare number is a verse; after a semicolon, a chapter (spike finding 8).
        QTest::newRow("comma, verse") << "John 3:16, 18" << QList{R("JHN", 3, 16, 3, 16), R("JHN", 3, 18, 3, 18)};
        QTest::newRow("comma, verses into the next chapter") << "John 3:16, 18-4:2"
                                                             << QList{R("JHN", 3, 16, 3, 16), R("JHN", 3, 18, 4, 2)};
        QTest::newRow("comma, verse range") << "John 3:16, 18-20"
                                            << QList{R("JHN", 3, 16, 3, 16), R("JHN", 3, 18, 3, 20)};
        QTest::newRow("semicolon, chapter") << "John 3:16; 4" << QList{R("JHN", 3, 16, 3, 16), R("JHN", 4, whole, 4, whole)};
        QTest::newRow("semicolon, chapter and verses") << "John 3:16; 4:1-3"
                                                       << QList{R("JHN", 3, 16, 3, 16), R("JHN", 4, 1, 4, 3)};
        QTest::newRow("comma after chapters") << "Ps 23, 24"
                                              << QList{R("PSA", 23, whole, 23, whole), R("PSA", 24, whole, 24, whole)};
        QTest::newRow("semicolon, another book") << "Rom 8:28; 1 Cor 13:4-7"
                                                 << QList{R("ROM", 8, 28, 8, 28), R("1CO", 13, 4, 13, 7)};
        QTest::newRow("comma, another book") << "Rom 8:28, 1 Cor 13:4"
                                             << QList{R("ROM", 8, 28, 8, 28), R("1CO", 13, 4, 13, 4)};

        // In a one-chapter book, "Jude 1" is the whole book and "Jude 3" is verse 3.
        QTest::newRow("one-chapter book, verse") << "Jude 3" << QList{R("JUD", 1, 3, 1, 3)};
        QTest::newRow("one-chapter book, verses") << "Jude 3-5" << QList{R("JUD", 1, 3, 1, 5)};
        QTest::newRow("one-chapter book, 1") << "Jude 1" << QList{R("JUD", 1, whole, 1, whole)};
        QTest::newRow("one-chapter book, chapter and verse") << "Jude 1:3" << QList{R("JUD", 1, 3, 1, 3)};
        QTest::newRow("one-chapter book, verse to chapter 1 verse") << "Jude 3-1:5" << QList{R("JUD", 1, 3, 1, 5)};
        QTest::newRow("one-chapter book, name only") << "Jude" << QList{R("JUD", 1, whole, 1, whole)};
        QTest::newRow("one-chapter book, comma") << "Philemon 4, 6"
                                                 << QList{R("PHM", 1, 4, 1, 4), R("PHM", 1, 6, 1, 6)};
    }

    void parsesReferences()
    {
        QFETCH(QString, text);
        QFETCH(QList<VerseRange>, expected);
        const ParsedReference parsed = parseReference(text);
        QVERIFY2(parsed.ok(), qPrintable(parsed.error));
        QCOMPARE(parsed.ranges, expected);
    }

    void parsesBookNames_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("code");
        const QList<std::pair<const char *, const char *>> cases{
            {"Romans", "ROM"}, {"Rom", "ROM"}, {"rom.", "ROM"}, {"Ro", "ROM"}, {"1 Cor", "1CO"}, {"1Cor", "1CO"},
            {"1 Co", "1CO"}, {"I Corinthians", "1CO"}, {"First Corinthians", "1CO"}, {"1st Corinthians", "1CO"},
            {"II Tim", "2TI"}, {"3 John", "3JN"}, {"iii jn", "3JN"}, {"Song of Songs", "SNG"},
            {"Song of Solomon", "SNG"}, {"Psalm", "PSA"}, {"Ps", "PSA"}, {"Psalms", "PSA"}, {"Phil", "PHP"},
            {"Philem", "PHM"}, {"Jude", "JUD"}, {"Judg", "JDG"}, {"Jn", "JHN"}, {"Jon", "JON"}, {"Ezek", "EZK"},
            {"Rev", "REV"}, {"Revelations", "REV"}, {"Matt", "MAT"}, {"Mk", "MRK"}, {"JHN", "JHN"},
            {"Phili", "PHP"}, {"Eccl", "ECC"}, {"Deut", "DEU"},
        };
        for (const auto &[name, code] : cases)
            QTest::newRow(name) << QString::fromUtf8(name) << QString::fromLatin1(code);
    }

    void parsesBookNames()
    {
        QFETCH(QString, name);
        QFETCH(QString, code);
        const ParsedReference parsed = parseReference(name + QStringLiteral(" 1:1"));
        QVERIFY2(parsed.ok(), qPrintable(parsed.error));
        QCOMPARE(parsed.ranges.first().book, code);
    }

    void formatsReferences_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("display");
        QTest::newRow("verse range") << "rom 8:28-39" << "Romans 8:28–39";
        QTest::newRow("across chapters") << "jn 3:16-4:2" << "John 3:16–4:2";
        QTest::newRow("one verse") << "jn 3:16" << "John 3:16";
        QTest::newRow("one psalm") << "ps 23" << "Psalm 23";
        QTest::newRow("verses of a psalm") << "ps 23:1-3" << "Psalm 23:1–3";
        QTest::newRow("several psalms") << "ps 1-2" << "Psalms 1–2";
        QTest::newRow("chapters") << "gen 1-2" << "Genesis 1–2";
        QTest::newRow("one-chapter book, verses") << "jude 3-5" << "Jude 3–5";
        QTest::newRow("one-chapter book, whole") << "jude" << "Jude";
        QTest::newRow("one-chapter book, verse 1") << "jude 1:1" << "Jude 1:1";
        QTest::newRow("next chapter, same book") << "1 cor 13:4-7; 14:1" << "1 Corinthians 13:4–7; 14:1";
        QTest::newRow("verses in the same chapter") << "jn 3:16, 18-20" << "John 3:16, 18–20";
        QTest::newRow("a verse after a range across chapters") << "jn 3:16-4:2, 5" << "John 3:16–4:2, 5";
        QTest::newRow("one-chapter book, verse list") << "philemon 4, 6" << "Philemon 4, 6";
        QTest::newRow("whole chapters, same book") << "ps 23, 24" << "Psalm 23; 24";
        QTest::newRow("another book") << "rom 8:28, 1 cor 13:4" << "Romans 8:28; 1 Corinthians 13:4";
    }

    void formatsReferences()
    {
        QFETCH(QString, text);
        QFETCH(QString, display);
        const ParsedReference parsed = parseReference(text);
        QVERIFY2(parsed.ok(), qPrintable(parsed.error));
        QCOMPARE(formatReference(parsed.ranges), display);
        // The display form reads back as the same ranges.
        QCOMPARE(parseReference(display).ranges, parsed.ranges);
    }

    void reportsWhatItCantRead_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("error");
        QTest::newRow("ambiguous abbreviation") << "Ju 3" << "'Ju' could be Judges or Jude";
        QTest::newRow("unknown book") << "Hezekiah 3" << "unknown book 'Hezekiah'";
        QTest::newRow("no chapter") << "Romans" << "'Romans' needs a chapter";
        QTest::newRow("no book") << "3:16" << "'3:16' needs a book name";
        QTest::newRow("verses backwards") << "John 3:18-16" << "'John 3:18-16' ends before it starts";
        QTest::newRow("chapters backwards") << "John 4-3" << "'John 4-3' ends before it starts";
        QTest::newRow("trailing comma") << "John 3:16," << "empty part in 'John 3:16,'";
        QTest::newRow("number as a word") << "John three" << "can't read 'John three'";
        QTest::newRow("second chapter of a one-chapter book") << "Jude 1-2:3" << "Jude has one chapter";
        QTest::newRow("one-chapter book, chapter 2") << "Jude 2:3" << "Jude has one chapter";
        QTest::newRow("one-chapter book, range into chapter 2") << "Jude 1:3-2:1" << "Jude has one chapter";
        QTest::newRow("empty") << "" << "empty part in ''";
        QTest::newRow("overlong number") << "John 3:16-99999999999" << "can't read 'John 3:16-99999999999'";
    }

    void reportsWhatItCantRead()
    {
        QFETCH(QString, text);
        QFETCH(QString, error);
        const ParsedReference parsed = parseReference(text);
        QVERIFY(!parsed.ok());
        QVERIFY(parsed.ranges.isEmpty());
        QCOMPARE(parsed.error, error);
    }

    void budgetMeasureWrapsWords()
    {
        const BudgetTextMeasure measure(10, 2, 0.1);
        QVERIFY(measure.fits(QString(), 0.1));
        QVERIFY(measure.fits(QStringLiteral("aaaa bbbb"), 0.1));
        QVERIFY(measure.fits(QStringLiteral("aaaa bbbb cccc dddd"), 0.1));
        QVERIFY(measure.fits(QStringLiteral("aaaaa bbbbb"), 0.1));   // wraps, not cut
        QVERIFY(!measure.fits(QStringLiteral("aaaa bbbb cccc dddd e"), 0.1));   // a third line
        QVERIFY(!measure.fits(QStringLiteral("abcdefghijk"), 0.1));   // a word wider than the frame
        // At half the size, lines hold twice the characters and the frame twice the lines.
        QVERIFY(measure.fits(QStringLiteral("aaaa bbbb cccc dddd e"), 0.05));
        QVERIFY(measure.fits(QStringLiteral("abcdefghijk"), 0.05));
    }

    void verseIds()
    {
        QCOMPARE(verseId(V(16, QStringLiteral("x"))), QStringLiteral("JHN.3.16"));
    }

    void fillsSlidesWithWholeVerses()
    {
        const QList<PassageSlide> slides = splitPassage(passage(fiveVerses()), oneLine, noShrink());
        QCOMPARE(slideTexts(slides),
                 (QStringList{QStringLiteral("1 xxxx 2 xxxx 3 xxxx"), QStringLiteral("4 xxxx 5 xxxx")}));
        QCOMPARE(slides[1].verses,
                 (QList<SlideVerse>{{3, QStringLiteral("xxxx"), false}, {4, QStringLiteral("xxxx"), false}}));
    }

    void emptyPassageHasNoSlides()
    {
        QVERIFY(splitPassage(passage({}), oneLine, noShrink()).isEmpty());
    }

    void breaksAtAParagraphRatherThanSqueezeInOneMoreVerse()
    {
        QList<Verse> verses = fiveVerses();
        verses[2].paragraph = true;   // verse 3 would end the first slide
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, noShrink())),
                 (QStringList{QStringLiteral("1 xxxx 2 xxxx"), QStringLiteral("3 xxxx 4 xxxx 5 xxxx")}));
    }

    void aParagraphMovesOnlyWhenItSharesTheNextSlide()
    {
        // Verse 2 fills most of the slide: moving it would give it a slide of its own.
        const BudgetTextMeasure threeLines(20, 3, 0.1);
        const QList<Verse> verses{V(1, QStringLiteral("aaaa")),
                                  V(2, QStringLiteral("bbbb cccc dddd eeee ffff gggg hhhh iiii"), true),
                                  V(3, QStringLiteral("jjjj kkkk llll mmmm nnnn"))};
        QCOMPARE(slideTexts(splitPassage(passage(verses), threeLines, noShrink())),
                 (QStringList{QStringLiteral("1 aaaa 2 bbbb cccc dddd eeee ffff gggg hhhh iiii"),
                              QStringLiteral("3 jjjj kkkk llll mmmm nnnn")}));
    }

    void aParagraphInsideASlideDoesntBreakIt()
    {
        QList<Verse> verses = fiveVerses();
        verses[1].paragraph = true;
        verses[3].paragraph = true;   // starts the second slide anyway
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, noShrink())),
                 (QStringList{QStringLiteral("1 xxxx 2 xxxx 3 xxxx"), QStringLiteral("4 xxxx 5 xxxx")}));
    }

    void aVerseTooBigForMaxSizeGetsASlideOfItsOwn()
    {
        // 25 characters: too long for one line at maxSize, fine on two at minSize.
        const QList<Verse> verses{V(1, QStringLiteral("xxxx")), V(2, QStringLiteral("aaaa bbbb cccc dddd eee")),
                                  V(3, QStringLiteral("xxxx"))};
        SplitOptions options = noShrink();
        options.minSize = 0.05;
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, options)),
                 (QStringList{QStringLiteral("1 xxxx"), QStringLiteral("2 aaaa bbbb cccc dddd eee"),
                              QStringLiteral("3 xxxx")}));
    }

    void splitsAVerseTooLongForMinSize_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("parts");

        QTest::newRow("at sentences") << "Aaaa bbbb. Cccc dddd. Eeee."
                                      << QStringList{"Aaaa bbbb.", "Cccc dddd. Eeee."};
        QTest::newRow("question and exclamation") << "Aaaa bbbb? Cccc dddd! Eeee."
                                                  << QStringList{"Aaaa bbbb?", "Cccc dddd! Eeee."};
        QTest::newRow("after a closing quote") << "He said, “Go.” Then they went."
                                               << QStringList{"He said, “Go.”", "Then they went."};
        QTest::newRow("then at clauses") << "Aaaa bbbb cccc, dddd eeee; ffff gggg."
                                         << QStringList{"Aaaa bbbb cccc,", "dddd eeee;", "ffff gggg."};
        QTest::newRow("colon") << "Aaaa bbbb: cccc dddd eeee."
                               << QStringList{"Aaaa bbbb:", "cccc dddd eeee."};
        QTest::newRow("then between words") << "Aaaa bbbb cccc dddd eeee ffff gggg"
                                            << QStringList{"Aaaa bbbb cccc", "dddd eeee ffff gggg"};
    }

    void splitsAVerseTooLongForMinSize()
    {
        QFETCH(QString, text);
        QFETCH(QStringList, parts);
        // Verse 2 is too long to share a slide with verse 1's last part.
        const QList<PassageSlide> slides =
            splitPassage(passage({V(1, text), V(2, QStringLiteral("xxxxxxxxxxxx"))}), oneLine, noShrink());

        QCOMPARE(slides.size(), parts.size() + 1);
        for (int i = 0; i < parts.size(); ++i) {
            QCOMPARE(slides[i].verses, (QList<SlideVerse>{{0, parts[i], i > 0}}));
            // Only the first part has the verse number.
            QCOMPARE(slides[i].text, i == 0 ? QStringLiteral("1 ") + parts[i] : parts[i]);
            QVERIFY2(oneLine.fits(slides[i].text, 0.1), qPrintable(slides[i].text));
        }
        QCOMPARE(slides.last().text, QStringLiteral("2 xxxxxxxxxxxx"));
    }

    void theLastPartOfACutVerseCanShareASlide()
    {
        // Six sentences, each its own part at maxSize; the verse doesn't fit even at minSize.
        const QString cut = QStringLiteral("Aaaa bbbb cccc. Dddd eeee ffff. Gggg hhhh iiii. "
                                           "Jjjj kkkk llll. Mmmm nnnn oooo. Pppp qqqq rrrr.");
        SplitOptions options = noShrink();
        options.minSize = 0.05;   // two lines of forty characters

        // Verse 2 fits beside the last part at maxSize.
        QList<PassageSlide> slides = splitPassage(passage({V(1, cut), V(2, QStringLiteral("xx"))}), oneLine, options);
        QCOMPARE(slides.size(), 6);
        QCOMPARE(slides.last().text, QStringLiteral("Pppp qqqq rrrr. 2 xx"));
        QCOMPARE(slides.last().verses,
                 (QList<SlideVerse>{{0, QStringLiteral("Pppp qqqq rrrr."), true}, {1, QStringLiteral("xx"), false}}));

        // Only at minSize, so only when the operator took the break out.
        const QList<Verse> longer{V(1, cut), V(2, QStringLiteral("xxxxxx"))};
        QCOMPARE(splitPassage(passage(longer), oneLine, options).size(), 7);
        options.breaks.insert(QStringLiteral("JHN.3.2"), SlideBreak::NotBefore);
        slides = splitPassage(passage(longer), oneLine, options);
        QCOMPARE(slides.size(), 6);
        QCOMPARE(slides.last().text, QStringLiteral("Pppp qqqq rrrr. 2 xxxxxx"));
    }

    void aMissingVerseIsItsNumberAlone()
    {
        const QList<Verse> verses{V(36, QStringLiteral("xxxx")), missingVerse(37), V(38, QStringLiteral("xxxx"))};
        const QList<PassageSlide> slides = splitPassage(passage(verses), oneLine, noShrink());
        QCOMPARE(slideTexts(slides), QStringList{QStringLiteral("36 xxxx 37 38 xxxx")});
        QCOMPARE(slides[0].verses[1], (SlideVerse{1, QString(), false}));

        // Its number is all it shows, so it keeps it with verse numbers off: a slide holding
        // only a missing verse is never blank.
        SplitOptions options = noShrink();
        options.verseNumbers = false;
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, options)), QStringList{QStringLiteral("xxxx 37 xxxx")});
        options.breaks.insert(QStringLiteral("JHN.3.37"), SlideBreak::Before);
        options.breaks.insert(QStringLiteral("JHN.3.38"), SlideBreak::Before);
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, options)),
                 (QStringList{QStringLiteral("xxxx"), QStringLiteral("37"), QStringLiteral("xxxx")}));

        // Even in a frame too small for its number, it isn't dropped.
        const BudgetTextMeasure tiny(1, 1, 0.1);
        QCOMPARE(slideTexts(splitPassage(passage({missingVerse(37)}), tiny, noShrink())), QStringList{QStringLiteral("37")});
    }

    void verseNumbers()
    {
        Verse merged = V(19, QStringLiteral("bbbb"));
        merged.verseEnd = 27;
        const QList<Verse> verses{V(0, QStringLiteral("Title")), V(1, QStringLiteral("aaaa")), merged};
        const BudgetTextMeasure wide(40, 1, 0.1);

        // A psalm title has no number; a merged verse shows its range.
        SplitOptions options = noShrink();
        QCOMPARE(slideTexts(splitPassage(passage(verses), wide, options)),
                 QStringList{QStringLiteral("Title 1 aaaa 19–27 bbbb")});

        options.verseNumbers = false;
        QCOMPARE(slideTexts(splitPassage(passage(verses), wide, options)),
                 QStringList{QStringLiteral("Title aaaa bbbb")});
    }

    void operatorBreakBeforeAlwaysStartsASlide()
    {
        SplitOptions options = noShrink();
        options.breaks.insert(QStringLiteral("JHN.3.2"), SlideBreak::Before);
        QCOMPARE(slideTexts(splitPassage(passage(fiveVerses()), oneLine, options)),
                 (QStringList{QStringLiteral("1 xxxx"), QStringLiteral("2 xxxx 3 xxxx 4 xxxx"), QStringLiteral("5 xxxx")}));
    }

    void notBeforeKeepsAVerseOnTheSlideWhileItFitsAtMinSize()
    {
        SplitOptions options = noShrink();
        options.minSize = 0.05;   // two lines of forty characters
        options.breaks.insert(QStringLiteral("JHN.3.4"), SlideBreak::NotBefore);
        QCOMPARE(slideTexts(splitPassage(passage(fiveVerses()), oneLine, options)),
                 (QStringList{QStringLiteral("1 xxxx 2 xxxx 3 xxxx 4 xxxx"), QStringLiteral("5 xxxx")}));

        // With no room even at minSize, the break stays where it has to be.
        options.minSize = 0.1;
        QCOMPARE(slideTexts(splitPassage(passage(fiveVerses()), oneLine, options)),
                 (QStringList{QStringLiteral("1 xxxx 2 xxxx 3 xxxx"), QStringLiteral("4 xxxx 5 xxxx")}));
    }

    void notBeforeStopsAParagraphBreak()
    {
        QList<Verse> verses = fiveVerses();
        verses[2].paragraph = true;
        SplitOptions options = noShrink();
        options.breaks.insert(QStringLiteral("JHN.3.3"), SlideBreak::NotBefore);
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, options)),
                 (QStringList{QStringLiteral("1 xxxx 2 xxxx 3 xxxx"), QStringLiteral("4 xxxx 5 xxxx")}));
    }

    void movedBreaksSurviveAResplit()
    {
        // The operator moved the break from before verse 4 to before verse 3.
        SplitOptions options = noShrink();
        options.breaks.insert(QStringLiteral("JHN.3.3"), SlideBreak::Before);
        options.breaks.insert(QStringLiteral("JHN.3.4"), SlideBreak::NotBefore);
        QCOMPARE(slideTexts(splitPassage(passage(fiveVerses()), oneLine, options)),
                 (QStringList{QStringLiteral("1 xxxx 2 xxxx"), QStringLiteral("3 xxxx 4 xxxx 5 xxxx")}));

        // Then the text changed (another translation, say) and the passage split again. On its
        // own it would split after verse 3; the moved break holds.
        QList<Verse> changed = fiveVerses();
        changed[0].text = QStringLiteral("yy");
        changed[3].text = QStringLiteral("zz");
        QCOMPARE(slideTexts(splitPassage(passage(changed), oneLine, noShrink())),
                 (QStringList{QStringLiteral("1 yy 2 xxxx 3 xxxx"), QStringLiteral("4 zz 5 xxxx")}));
        QCOMPARE(slideTexts(splitPassage(passage(changed), oneLine, options)),
                 (QStringList{QStringLiteral("1 yy 2 xxxx"), QStringLiteral("3 xxxx 4 zz 5 xxxx")}));
    }

    void aBreakMovedEarlier()
    {
        const QList<Verse> verses{V(1, QStringLiteral("x")), V(2, QStringLiteral("x")),
                                  V(3, QStringLiteral("aaaa bbbbb")), V(4, QStringLiteral("xxxxxxx"))};
        SplitOptions options = noShrink();
        options.minSize = 0.05;   // two lines of forty characters
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, options)),
                 (QStringList{QStringLiteral("1 x 2 x 3 aaaa bbbbb"), QStringLiteral("4 xxxxxxx")}));

        // From before verse 4 to before verse 3. Before on 3 alone leaves the break before 4.
        options.breaks.insert(QStringLiteral("JHN.3.3"), SlideBreak::Before);
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, options)),
                 (QStringList{QStringLiteral("1 x 2 x"), QStringLiteral("3 aaaa bbbbb"), QStringLiteral("4 xxxxxxx")}));
        // NotBefore on the old place takes it out.
        options.breaks.insert(QStringLiteral("JHN.3.4"), SlideBreak::NotBefore);
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, options)),
                 (QStringList{QStringLiteral("1 x 2 x"), QStringLiteral("3 aaaa bbbbb 4 xxxxxxx")}));
    }

    void aBreakMovedSeveralVersesLater()
    {
        QList<Verse> verses = fiveVerses();
        verses << V(6, QStringLiteral("xxxx")) << V(7, QStringLiteral("xxxx"));
        SplitOptions options = noShrink();
        options.minSize = 0.05;   // two lines of forty characters
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, options)),
                 (QStringList{QStringLiteral("1 xxxx 2 xxxx 3 xxxx"), QStringLiteral("4 xxxx 5 xxxx 6 xxxx"),
                              QStringLiteral("7 xxxx")}));

        // From before verse 4 to before verse 6: NotBefore on 4 and 5, Before on 6.
        options.breaks.insert(QStringLiteral("JHN.3.4"), SlideBreak::NotBefore);
        options.breaks.insert(QStringLiteral("JHN.3.5"), SlideBreak::NotBefore);
        options.breaks.insert(QStringLiteral("JHN.3.6"), SlideBreak::Before);
        QCOMPARE(slideTexts(splitPassage(passage(verses), oneLine, options)),
                 (QStringList{QStringLiteral("1 xxxx 2 xxxx 3 xxxx 4 xxxx 5 xxxx"), QStringLiteral("6 xxxx 7 xxxx")}));
    }

    // #205: the template options for scripture, from the template's "scripture" key.
    void scriptureOptionsComeFromTheTemplate()
    {
        Template t = builtInScriptureTemplate();
        QCOMPARE(scriptureOptions(t), ScriptureOptions{});
        t.extra["scripture"] = QJsonObject{{"verseNumbers", false}, {"wordsOfJesusInRed", true},
                                           {"wordsOfJesusColor", "#cc0000"}, {"translatorsItalics", false},
                                           {"lordInSmallCaps", false}, {"psalmTitles", false},
                                           {"attribution", "last_slide"}};
        const ScriptureOptions o = scriptureOptions(t);
        QVERIFY(!o.verseNumbers && o.wordsOfJesusInRed && !o.translatorsItalics && !o.lordInSmallCaps
                && !o.psalmTitles && !o.attributionOnEverySlide);
        QCOMPARE(o.wordsOfJesusColor, QStringLiteral("#cc0000"));

        // A value of the wrong type keeps the default.
        t.extra["scripture"] = QJsonObject{{"verseNumbers", "no"}, {"wordsOfJesusColor", "red"}, {"attribution", 3}};
        QCOMPARE(scriptureOptions(t), ScriptureOptions{});

        // A template with no attribution region gets it at the end of the passage (liveItem).
        QVERIFY(scriptureOptions(builtInLyricsTemplate()).attributionInPassage);
    }

    // The splitter leaves room for an attribution that ends the passage, so it isn't elided.
    void anAttributionInThePassageIsMeasured()
    {
        FakeSource source;
        source.passages["KJV"] = john3();
        ScriptureOptions options;
        const auto expand = [&] {
            return expandScripture(item("John 3:16-18"), source, {{"KJV", "King James Version"}}, options,
                                   noShrinkStyle(), twoLines);
        };
        QCOMPARE(expand().song->groups.size(), 2);
        options.attributionInPassage = true;
        const ScriptureExpansion e = expand();
        // "17 For God sent" no longer fits beside verse 16 with "King James Version" after it.
        QVERIFY(e.song->groups.size() > 2);
        QCOMPARE(e.song->groups[0].slides[0], QStringLiteral("16 For God so loved"));
    }

    // #205 review: a group's id comes from the verse it starts with, not its place, so a
    // re-split that moves earlier breaks leaves later slides' ids alone and what's live
    // keeps its place.
    void aSlidesIdFollowsItsFirstVerse()
    {
        FakeSource source;
        source.passages["KJV"] = {Verse{"PSA", 23, 0, 0, false, "Tttttttt", "Tttttttt", false},
                                  Verse{"PSA", 23, 1, 1, false, "aaaa", "aaaa", false},
                                  Verse{"PSA", 23, 2, 2, false, "bbbb", "bbbb", false},
                                  Verse{"PSA", 23, 2, 2, false, "bbbb", "bbbb", false}};   // "Ps 23:2; 23:2"
        const BudgetTextMeasure narrow(10, 1, 0.1);
        ScriptureOptions options;
        const ScriptureExpansion withTitle = expandScripture(item("Psalm 23"), source, {{"KJV", "KJV"}}, options,
                                                             noShrinkStyle(), narrow);
        options.psalmTitles = false;
        const ScriptureExpansion without = expandScripture(item("Psalm 23"), source, {{"KJV", "KJV"}}, options,
                                                           noShrinkStyle(), narrow);
        QVERIFY(withTitle.song && without.song);
        QCOMPARE(withTitle.song->groups.size(), 4);
        QCOMPARE(without.song->groups.size(), 3);
        QCOMPARE(withTitle.song->groups[2].id, without.song->groups[1].id);   // starts with verse 2
        QCOMPARE(withTitle.song->groups[3].id, without.song->groups[2].id);   // verse 2 again
        QVERIFY(without.song->groups[1].id != without.song->groups[2].id);
    }

    // A passage too long to be a reading shows its start, and says so, rather than tie up the
    // operator's screen splitting all of it.
    void aVeryLongPassageIsCut()
    {
        FakeSource source;
        for (int v = 1; v <= kMaxScriptureVerses + 1; ++v)
            source.passages["KJV"] << Verse{"PSA", 119, v, v, false, "xxxx", "xxxx", false};
        const BudgetTextMeasure wide(80, 1, 0.1);
        const ScriptureExpansion e = expandScripture(item("Psalm 119"), source, {{"KJV", "KJV"}}, {}, noShrinkStyle(),
                                                     wide);
        QVERIFY(e.song);
        QVERIFY(e.song->groups.last().label.endsWith(QString::number(kMaxScriptureVerses)));
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains(QString::number(kMaxScriptureVerses)), qPrintable(e.warnings[0]));
    }

    void styledVerseMarkup_data()
    {
        QTest::addColumn<QString>("markup");
        QTest::addColumn<bool>("on");   // every option on, or every one off
        QTest::addColumn<QString>("styled");

        QTest::newRow("words of Jesus, red") << "said, <wj>Follow me</wj>." << true
                                             << "said, <font color=\"#ff5a5a\">Follow me</font>.";
        QTest::newRow("words of Jesus, plain") << "said, <wj>Follow me</wj>." << false << "said, Follow me.";
        QTest::newRow("translators' words") << "Then <i>more</i> words" << true << "Then <i>more</i> words";
        QTest::newRow("translators' words, plain") << "Then <i>more</i> words" << false << "Then more words";
        QTest::newRow("small caps") << "the <sc>Lord</sc> is" << true << "the L<font size=\"2\">ORD</font> is";
        QTest::newRow("small caps, two words") << "<sc>Lord God</sc>" << true
                                               << "L<font size=\"2\">ORD</font> G<font size=\"2\">OD</font>";
        QTest::newRow("small caps, plain") << "the <sc>Lord</sc> is" << false << "the Lord is";
        QTest::newRow("nested") << "<wj>words <i>of</i> red</wj>" << true
                                << "<font color=\"#ff5a5a\">words <i>of</i> red</font>";
        QTest::newRow("poetry break") << "First line,<br>second line." << true << "First line, second line.";
        QTest::newRow("escaped text stays escaped") << "Last &lt;one&gt; &amp; more." << true
                                                    << "Last &lt;one&gt; &amp; more.";
    }

    void styledVerseMarkup()
    {
        QFETCH(QString, markup);
        QFETCH(bool, on);
        QFETCH(QString, styled);
        ScriptureOptions options;
        options.wordsOfJesusInRed = on;
        options.translatorsItalics = on;
        options.lordInSmallCaps = on;
        QCOMPARE(visualis::styledVerseMarkup(markup, options), styled);
    }

    // #205: each slide becomes a group labelled with its verses, carrying its passage plain for
    // the stage and styled for the audience, and its reference and attribution.
    void aPassageExpandsToOneGroupPerSlide()
    {
        FakeSource source;
        source.passages["KJV"] = john3();
        const ScriptureExpansion e = expandScripture(item("John 3:16-18"), source, {{"KJV", "KJV"}}, {}, noShrinkStyle(),
                                                     twoLines);
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY(e.warnings.isEmpty());
        const Song &song = *e.song;
        QCOMPARE(song.title, QStringLiteral("John 3:16-18"));
        QCOMPARE(song.defaultTemplate, builtInScriptureTemplateId());
        QVERIFY(song.arrangements.isEmpty());
        QCOMPARE(song.groups.size(), 2);
        QCOMPARE(song.groups[0].label, QStringLiteral("John 3:16–17"));
        QCOMPARE(song.groups[1].label, QStringLiteral("John 3:18"));
        QCOMPARE(song.groups[0].slides, QStringList{QStringLiteral("16 For God so loved 17 For God sent")});
        QCOMPARE(song.groups[0].regionText["main"],
                 QStringLiteral("<font size=\"1\">16</font> For God so loved <font size=\"1\">17</font> For God sent"));
        QCOMPARE(song.groups[1].regionText["main"],
                 QStringLiteral("<font size=\"1\">18</font> He that believeth on him is not L<font size=\"2\">ORD</font>"));
        for (const Group &g : song.groups) {
            QCOMPARE(g.regionText["reference"], g.label);
            QCOMPARE(g.regionText["attribution"], QStringLiteral("KJV"));   // on every slide by default
        }
        QVERIFY(songLimitError(song).isEmpty());

        // The same groups each time the service loads.
        const ScriptureExpansion again = expandScripture(item("John 3:16-18"), source, {{"KJV", "KJV"}}, {},
                                                         noShrinkStyle(), twoLines);
        QVERIFY(again.song);
        QCOMPARE(again.song->groups[0].id, song.groups[0].id);
        QVERIFY(song.groups[0].id != song.groups[1].id);
    }

    void theAttributionCanBeOnTheLastSlideOnly()
    {
        FakeSource source;
        source.passages["KJV"] = john3();
        ScriptureOptions options;
        options.attributionOnEverySlide = false;
        const ScriptureExpansion e = expandScripture(item("John 3:16-18"), source, {{"KJV", "King & James"}}, options,
                                                     noShrinkStyle(), twoLines);
        QVERIFY(e.song);
        QVERIFY(!e.song->groups[0].regionText.contains("attribution"));
        QCOMPARE(e.song->groups[1].regionText["attribution"], QStringLiteral("King &amp; James"));
    }

    void verseNumbersAndPsalmTitlesAreOptions()
    {
        FakeSource source;
        source.passages["KJV"] = {Verse{"PSA", 23, 0, 0, false, "A Psalm of David.", "A Psalm of David.", false},
                                  Verse{"PSA", 23, 1, 1, false, "The Lord is my shepherd",
                                        "The <sc>Lord</sc> is my shepherd", false}};
        const BudgetTextMeasure wide(80, 2, 0.1);
        ScriptureExpansion e = expandScripture(item("Psalm 23:1"), source, {{"KJV", "KJV"}}, {}, noShrinkStyle(), wide);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups[0].slides[0], QStringLiteral("A Psalm of David. 1 The Lord is my shepherd"));
        QCOMPARE(e.song->groups[0].label, QStringLiteral("Psalm 23:1"));   // the title isn't a verse

        ScriptureOptions options;
        options.psalmTitles = false;
        options.verseNumbers = false;
        e = expandScripture(item("Psalm 23:1"), source, {{"KJV", "KJV"}}, options, noShrinkStyle(), wide);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups[0].slides[0], QStringLiteral("The Lord is my shepherd"));
        QCOMPARE(e.song->groups[0].regionText["main"], QStringLiteral("The L<font size=\"2\">ORD</font> is my shepherd"));
    }

    // A verse cut across slides keeps its markup on neither part: the parts are plain text.
    void aCutVerseIsPlainText()
    {
        FakeSource source;
        source.passages["KJV"] = {Verse{"JHN", 3, 16, 16, false, "Aaaa bbbb. Cccc < dddd.",
                                        "<wj>Aaaa bbbb. Cccc &lt; dddd.</wj>", false}};
        const BudgetTextMeasure narrow(14, 1, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:16"), source, {{"KJV", "KJV"}}, {}, noShrinkStyle(),
                                                     narrow);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups.size(), 2);
        QCOMPARE(e.song->groups[0].regionText["main"], QStringLiteral("<font size=\"1\">16</font> Aaaa bbbb."));
        QCOMPARE(e.song->groups[1].regionText["main"], QStringLiteral("Cccc &lt; dddd."));
        QCOMPARE(e.song->groups[1].label, QStringLiteral("John 3:16"));
    }

    // A missing verse is its number alone, as the splitter shows it.
    void aMissingVerseIsItsNumber()
    {
        FakeSource source;
        Verse missing{"ACT", 8, 37, 37, false, {}, {}, true};
        source.passages["WEB"] = {Verse{"ACT", 8, 36, 36, false, "A verse.", "A verse.", false}, missing};
        const ScriptureExpansion e = expandScripture(item("Acts 8:36-37"), source, {{"WEB", "WEB"}}, {},
                                                     noShrinkStyle(), twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups[0].regionText["main"],
                 QStringLiteral("<font size=\"1\">36</font> A verse. <font size=\"1\">37</font>"));
    }

    // A translation that can't give the passage gives way to the next, and the item says so.
    void aMissingTranslationFallsBack()
    {
        FakeSource source;
        source.passages["BSB"] = john3();
        const ScriptureExpansion e = expandScripture(item("John 3:16-18"), source, {{"ESV", "ESV"}, {"BSB", "BSB"}}, {},
                                                     noShrinkStyle(), twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups[0].regionText["attribution"], QStringLiteral("BSB"));
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("ESV") && e.warnings[0].contains("BSB"), qPrintable(e.warnings[0]));
    }

    void whatCantBeShownIsSaid_data()
    {
        QTest::addColumn<QString>("reference");
        QTest::addColumn<QString>("warning");
        QTest::newRow("unreadable reference") << "Ju 3" << "Couldn't read the reference";
        // Every translation tried says why: the fallback's reason matters as much as the default's.
        QTest::newRow("no translation has it, default") << "John 3:16" << "no such translation: KJV";
        QTest::newRow("no translation has it, fallback") << "John 3:16" << "no such translation: BSB";
        QTest::newRow("no reference") << "" << "has no reference";
    }

    void whatCantBeShownIsSaid()
    {
        QFETCH(QString, reference);
        QFETCH(QString, warning);
        FakeSource source;   // has nothing
        ServiceItem i = item(reference);
        i.title.clear();
        const ScriptureExpansion e = expandScripture(i, source, {{"KJV", "KJV"}, {"BSB", "BSB"}}, {}, noShrinkStyle(),
                                                     twoLines);
        QVERIFY(!e.song);
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains(warning), qPrintable(e.warnings[0]));
    }

    // #209: the side-by-side template has a second column and its attribution.
    void theSideBySideTemplateHasTwoColumns()
    {
        const Template t = builtInSideBySideScriptureTemplate();
        QCOMPARE(t.id, builtInSideBySideScriptureTemplateId());
        QCOMPARE(t.kind, TemplateKind::Scripture);
        for (const char *region : {"main", "main_2", "reference", "attribution", "attribution_2"})
            QVERIFY2(t.region(QLatin1String(region)), region);
        const QRectF left = t.region("main")->style.frame, right = t.region("main_2")->style.frame;
        QVERIFY(left.right() < right.left());
        QCOMPARE(left.width(), right.width());
        QVERIFY(isBuiltInTemplate(t.id));
        QCOMPARE(builtInTemplate(t.id)->name, t.name);

        const ScriptureOptions o = scriptureOptions(t);
        QVERIFY(o.secondColumn && o.secondAttribution);
        QVERIFY(!scriptureOptions(builtInScriptureTemplate()).secondColumn);
    }

    // #209: side by side pairs verses by number. A verse one translation leaves out, or has no
    // text for, is a gap: its number alone, and the verses after it stay in line.
    void sideBySidePairsVersesByNumber_data()
    {
        QTest::addColumn<bool>("marked");
        QTest::newRow("verse left out") << false;
        QTest::newRow("verse marked missing") << true;
    }

    void sideBySidePairsVersesByNumber()
    {
        QFETCH(bool, marked);
        RangedSource source;
        source.bibles["KJV"] = {V(16, "A sixteen"), V(17, "A seventeen"), V(18, "A eighteen")};
        source.bibles["WEB"] = {V(16, "B sixteen"), V(18, "B eighteen")};
        if (marked)
            source.bibles["WEB"].insert(1, missingVerse(17));
        const BudgetTextMeasure wide(80, 4, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:16-18"), source, {only("KJV"), only("WEB")},
                                                     ScriptureLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     wide);
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
        QCOMPARE(e.song->defaultTemplate, builtInSideBySideScriptureTemplateId());
        QCOMPARE(e.song->groups.size(), 1);
        const Group &g = e.song->groups[0];
        QCOMPARE(g.label, QStringLiteral("John 3:16–18"));
        QCOMPARE(g.regionText["main"], numbered({{16, "A sixteen"}, {17, "A seventeen"}, {18, "A eighteen"}}));
        QCOMPARE(g.regionText["main_2"], numbered({{16, "B sixteen"}, {17, ""}, {18, "B eighteen"}}));
        QCOMPARE(g.regionText["reference"], QStringLiteral("John 3:16–18"));
        QCOMPARE(g.regionText["attribution"], QStringLiteral("KJV"));
        QCOMPARE(g.regionText["attribution_2"], QStringLiteral("WEB"));
        QCOMPARE(g.slides, QStringList{QStringLiteral("16 A sixteen 17 A seventeen 18 A eighteen\n"
                                                      "16 B sixteen 17 18 B eighteen")});
        QVERIFY(songLimitError(*e.song).isEmpty());
    }

    // #209 acceptance: WEB has Romans 16:25-27 at 14:24-26 (spike finding 5). Side by side, they
    // pair with the others' 16:25-27, whichever translation comes first, and don't show in 14.
    void theRomansDoxologyPairsWhereWebMovedIt_data()
    {
        QTest::addColumn<QString>("reference");
        QTest::addColumn<bool>("webFirst");
        QTest::addColumn<QString>("label");
        QTest::addColumn<QList<int>>("verses");

        QTest::newRow("16:24-27") << "Romans 16:24-27" << false << "Romans 16:24–27" << QList<int>{24, 25, 26, 27};
        QTest::newRow("16:25-27") << "Romans 16:25-27" << false << "Romans 16:25–27" << QList<int>{25, 26, 27};
        QTest::newRow("16:26") << "Romans 16:26" << false << "Romans 16:26" << QList<int>{26};
        QTest::newRow("WEB first") << "Romans 16:25-27" << true << "Romans 16:25–27" << QList<int>{25, 26, 27};
        QTest::newRow("14-16") << "Romans 14-16" << false << "Romans 14:22–16:27"
                               << QList<int>{22, 23, 24, 25, 26, 27};
        QTest::newRow("14-16, WEB first") << "Romans 14-16" << true << "Romans 14:22–16:27"
                                          << QList<int>{22, 23, 24, 25, 26, 27};
    }

    void theRomansDoxologyPairsWhereWebMovedIt()
    {
        QFETCH(QString, reference);
        QFETCH(bool, webFirst);
        QFETCH(QString, label);
        QFETCH(QList<int>, verses);
        RangedSource source;
        source.bibles["KJV"] = romansStandard();
        source.bibles["WEB"] = romansMoved();
        const BudgetTextMeasure wide(200, 4, 0.1);
        QList<QList<ScriptureTranslation>> shown{only("KJV"), only("WEB")};
        if (webFirst)
            std::swap(shown[0], shown[1]);
        const ScriptureExpansion e = expandScripture(item(reference), source, shown, ScriptureLayout::SideBySide,
                                                     sideBySideOptions(), noShrinkStyle(), wide);
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
        QCOMPARE(e.song->groups.size(), 1);
        QCOMPARE(e.song->groups[0].label, label);

        const QHash<int, QString> kjv{{22, "Std 14.22"}, {23, "Std 14.23"}, {24, "Std 16.24"},
                                      {25, "Std doxology a"}, {26, "Std doxology b"}, {27, "Std doxology c"}};
        const QHash<int, QString> web{{22, "Web 14.22"}, {23, "Web 14.23"}, {24, "Web 16.24"},
                                      {25, "Web doxology a"}, {26, "Web doxology b"}, {27, "Web doxology c"}};
        QList<std::pair<int, QString>> kjvShown, webShown;
        for (int v : verses) {
            kjvShown << std::pair{v, kjv[v]};
            webShown << std::pair{v, web[v]};
        }
        QCOMPARE(e.song->groups[0].regionText["main"], numbered(webFirst ? webShown : kjvShown));
        QCOMPARE(e.song->groups[0].regionText["main_2"], numbered(webFirst ? kjvShown : webShown));
    }

    // #209 acceptance: a side-by-side slide holds what fits of the longer verse of each pair.
    void sideBySideSplitsByTheLongerColumn()
    {
        RangedSource source;
        for (int n = 1; n <= 5; ++n) {
            source.bibles["KJV"] << V(n, "xxxx");      // three to a line alone
            source.bibles["WEB"] << V(n, "xxxxxxx");   // two to a line
        }
        ScriptureExpansion e = expandScripture(item("John 3:1-5"), source, {only("KJV"), only("WEB")},
                                               ScriptureLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                               oneLine);
        QVERIFY(e.song);
        QStringList labels;
        for (const Group &g : e.song->groups)
            labels << g.label;
        QCOMPARE(labels, (QStringList{"John 3:1–2", "John 3:3–4", "John 3:5"}));
        QCOMPARE(e.song->groups[0].regionText["main"], numbered({{1, "xxxx"}, {2, "xxxx"}}));
        QCOMPARE(e.song->groups[0].regionText["main_2"], numbered({{1, "xxxxxxx"}, {2, "xxxxxxx"}}));

        // The longer of each pair: each column alone fits one line, but verse 1's longer
        // half and verse 2's don't share one.
        source.bibles["KJV"] = {V(1, "aaaaaaaaaaaa"), V(2, "bb")};
        source.bibles["WEB"] = {V(1, "cc"), V(2, "dddddddddddd")};
        e = expandScripture(item("John 3:1-2"), source, {only("KJV"), only("WEB")}, ScriptureLayout::SideBySide,
                            sideBySideOptions(), noShrinkStyle(), oneLine);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups.size(), 2);
    }

    // A verse too long for a slide is cut in both columns, the shorter at the same places
    // along its length, so the halves stay side by side.
    void aCutVerseIsCutInBothColumns()
    {
        RangedSource source;
        source.bibles["KJV"] = {V(16, "Aaaa bbbb. Cccc dddd.")};
        source.bibles["WEB"] = {V(16, "Eeee ffff gggg")};
        const BudgetTextMeasure narrow(14, 1, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:16"), source, {only("KJV"), only("WEB")},
                                                     ScriptureLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     narrow);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups.size(), 2);
        QCOMPARE(e.song->groups[0].regionText["main"], numbered({{16, "Aaaa bbbb."}}));
        QCOMPARE(e.song->groups[1].regionText["main"], QStringLiteral("Cccc dddd."));
        QCOMPARE(e.song->groups[0].regionText["main_2"], numbered({{16, "Eeee"}}));
        QCOMPARE(e.song->groups[1].regionText["main_2"], QStringLiteral("ffff gggg"));
        QVERIFY(e.song->groups[0].id != e.song->groups[1].id);
    }

    // #209: alternating shows each slide's verses in the first translation, then the same
    // verses in the next, split on their own to fit.
    void alternatingShowsEachChunkOncePerTranslation()
    {
        RangedSource source;
        for (int n = 1; n <= 5; ++n) {
            source.bibles["KJV"] << V(n, "xxxx");
            source.bibles["WEB"] << V(n, "xxxxxxx");
        }
        ScriptureOptions options;
        const auto expand = [&] {
            return expandScripture(item("John 3:1-5"), source, {only("KJV"), only("WEB")}, ScriptureLayout::Alternating,
                                   options, noShrinkStyle(), oneLine);
        };
        ScriptureExpansion e = expand();
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY(e.warnings.isEmpty());
        QCOMPARE(e.song->defaultTemplate, builtInScriptureTemplateId());
        QStringList labels, references, attributions;
        QSet<QUuid> ids;
        for (const Group &g : e.song->groups) {
            labels << g.label;
            references << g.regionText["reference"];
            attributions << g.regionText.value("attribution");
            ids << g.id;
            QVERIFY(!g.regionText.contains("main_2"));
        }
        QCOMPARE(labels, (QStringList{"John 3:1–3 (KJV)", "John 3:1–2 (WEB)", "John 3:3 (WEB)", "John 3:4–5 (KJV)",
                                      "John 3:4–5 (WEB)"}));
        QCOMPARE(references, (QStringList{"John 3:1–3", "John 3:1–2", "John 3:3", "John 3:4–5", "John 3:4–5"}));
        QCOMPARE(attributions, (QStringList{"KJV", "WEB", "WEB", "KJV", "WEB"}));
        QCOMPARE(ids.size(), 5);
        QCOMPARE(e.song->groups[1].regionText["main"], numbered({{1, "xxxxxxx"}, {2, "xxxxxxx"}}));

        // On the last slide only: each translation's last.
        options.attributionOnEverySlide = false;
        e = expand();
        QVERIFY(e.song);
        attributions.clear();
        for (const Group &g : e.song->groups)
            attributions << g.regionText.value("attribution");
        QCOMPARE(attributions, (QStringList{"", "", "", "KJV", "WEB"}));
    }

    // Side by side in a template with no second column would lose a translation, so the
    // translations alternate, and the item says why.
    void sideBySideWithoutASecondColumnAlternates()
    {
        RangedSource source;
        source.bibles["KJV"] = john3();
        source.bibles["WEB"] = john3();
        const ScriptureExpansion e = expandScripture(item("John 3:16-18"), source, {only("KJV"), only("WEB")},
                                                     ScriptureLayout::SideBySide, ScriptureOptions{}, noShrinkStyle(),
                                                     twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("main_2"), qPrintable(e.warnings[0]));
        QCOMPARE(e.song->groups.size(), 4);   // two slides in each
        QVERIFY(e.song->groups[1].label.endsWith("(WEB)"));
        QCOMPARE(e.song->defaultTemplate, builtInScriptureTemplateId());
    }

    // A template with main_2 but no attribution_2 ends the second column with its
    // attribution, so it can't silently disappear.
    void aSecondAttributionWithNoRegionEndsItsColumn()
    {
        RangedSource source;
        source.bibles["KJV"] = {V(16, "A sixteen")};
        source.bibles["WEB"] = {V(16, "B sixteen")};
        Template t = builtInSideBySideScriptureTemplate();
        t.regions.removeIf([](const TextRegion &r) { return r.id == QLatin1String("attribution_2"); });
        const BudgetTextMeasure wide(80, 4, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:16"), source, {only("KJV"), {{"WEB", "W & B"}}},
                                                     ScriptureLayout::SideBySide, scriptureOptions(t), noShrinkStyle(),
                                                     wide);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups[0].regionText["main_2"], numbered({{16, "B sixteen"}}) + "<br>W &amp; B");
        QVERIFY(!e.song->groups[0].regionText.contains("attribution_2"));
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("attribution_2"), qPrintable(e.warnings[0]));
    }

    // Each translation shown falls back on its own; one already shown isn't shown twice.
    void eachTranslationFallsBackOnItsOwn()
    {
        RangedSource source;
        source.bibles["BSB"] = john3();
        source.bibles["WEB"] = john3();
        ScriptureExpansion e = expandScripture(item("John 3:16-18"), source,
                                               {{{"ESV", "ESV"}, {"BSB", "BSB"}}, {{"WEB", "WEB"}, {"BSB", "BSB"}}},
                                               ScriptureLayout::SideBySide, sideBySideOptions(), noShrinkStyle(), twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups[0].regionText["attribution"], QStringLiteral("BSB"));
        QCOMPARE(e.song->groups[0].regionText["attribution_2"], QStringLiteral("WEB"));
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("ESV") && e.warnings[0].contains("BSB"), qPrintable(e.warnings[0]));

        e = expandScripture(item("John 3:16-18"), source, {{{"BSB", "BSB"}}, {{"ESV", "ESV"}, {"BSB", "BSB"}}},
                            ScriptureLayout::SideBySide, sideBySideOptions(), noShrinkStyle(), twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("ESV"), qPrintable(e.warnings[0]));
        QVERIFY(!e.song->groups[0].regionText.contains("main_2"));

        // None of them: no song, and why.
        e = expandScripture(item("John 3:16-18"), source, {only("ESV"), only("NIV")}, ScriptureLayout::SideBySide,
                            sideBySideOptions(), noShrinkStyle(), twoLines);
        QVERIFY(!e.song);
        QVERIFY2(e.warnings.join(' ').contains("ESV") && e.warnings.join(' ').contains("NIV"),
                 qPrintable(e.warnings.join('\n')));
    }

    // More than one translation is cut at kMaxScriptureVerses pairs too.
    void aVeryLongPassageSideBySideIsCut()
    {
        RangedSource source;
        for (int v = 1; v <= kMaxScriptureVerses + 1; ++v) {
            source.bibles["KJV"] << Verse{"PSA", 119, v, v, false, "x", "x", false};
            source.bibles["WEB"] << Verse{"PSA", 119, v, v, false, "y", "y", false};
        }
        const BudgetTextMeasure huge(10000, 10, 0.1);
        const ScriptureExpansion e = expandScripture(item("Psalm 119"), source, {only("KJV"), only("WEB")},
                                                     ScriptureLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     huge);
        QVERIFY(e.song);
        QCOMPARE(e.warnings.size(), 1);
        QCOMPARE(e.song->groups.last().label, QStringLiteral("Psalm 119:1–%1").arg(kMaxScriptureVerses));
    }

private:
    // A passage as StyledText with each verse's number before it: {{16, "For God"}, {17, ""}}.
    static QString numbered(const QList<std::pair<int, QString>> &verses)
    {
        QStringList parts;
        for (const auto &[n, text] : verses)
            parts << QStringLiteral("<font size=\"1\">%1</font>%2").arg(n).arg(text.isEmpty() ? QString() : " " + text);
        return parts.join(' ');
    }
};

QTEST_GUILESS_MAIN(ScriptureTest)
#include "tst_scripture.moc"
