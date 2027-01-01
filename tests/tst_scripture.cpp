#include "scripture/expansion.h"
#include "scripture/itempassage.h"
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
        // #311: when more verses follow it, "1" is verse 1, not the whole book.
        QTest::newRow("one-chapter book, 1 and a verse") << "Jude 1, 2" << QList{R("JUD", 1, 1, 1, 1), R("JUD", 1, 2, 1, 2)};
        QTest::newRow("one-chapter book, 1 and verses") << "Jude 1, 3-5"
                                                        << QList{R("JUD", 1, 1, 1, 1), R("JUD", 1, 3, 1, 5)};
        QTest::newRow("one-chapter book, 1 and verses, en dash") << "Jude 1, 3–5"
                                                                 << QList{R("JUD", 1, 1, 1, 1), R("JUD", 1, 3, 1, 5)};
        QTest::newRow("one-chapter book, 1; a verse") << "Jude 1; 3" << QList{R("JUD", 1, 1, 1, 1), R("JUD", 1, 3, 1, 3)};
        QTest::newRow("one-chapter book, 1, 1") << "Jude 1, 1" << QList{R("JUD", 1, 1, 1, 1), R("JUD", 1, 1, 1, 1)};
        QTest::newRow("Obadiah 1, 2") << "Obadiah 1, 2" << QList{R("OBA", 1, 1, 1, 1), R("OBA", 1, 2, 1, 2)};
        QTest::newRow("Philemon 1, 2") << "Philemon 1, 2" << QList{R("PHM", 1, 1, 1, 1), R("PHM", 1, 2, 1, 2)};
        QTest::newRow("2 John 1, 2") << "2 John 1, 2" << QList{R("2JN", 1, 1, 1, 1), R("2JN", 1, 2, 1, 2)};
        QTest::newRow("3 John 1, 2") << "3 John 1, 2" << QList{R("3JN", 1, 1, 1, 1), R("3JN", 1, 2, 1, 2)};
        // #326: a "1" followed by more verses that name the book again is also verse 1.
        QTest::newRow("one-chapter book, 1; the book again and a verse")
            << "Jude 1; Jude 3" << QList{R("JUD", 1, 1, 1, 1), R("JUD", 1, 3, 1, 3)};
        QTest::newRow("one-chapter book, 1, the book again and verses")
            << "Jude 1, Jude 3-5" << QList{R("JUD", 1, 1, 1, 1), R("JUD", 1, 3, 1, 5)};
        QTest::newRow("one-chapter book, 1; the book abbreviated and a verse")
            << "Jude 1; Jud 3" << QList{R("JUD", 1, 1, 1, 1), R("JUD", 1, 3, 1, 3)};
        QTest::newRow("Obadiah 1; Obadiah 2") << "Obadiah 1; Obadiah 2" << QList{R("OBA", 1, 1, 1, 1), R("OBA", 1, 2, 1, 2)};
        QTest::newRow("Philemon 1; Philemon 2")
            << "Philemon 1; Philemon 2" << QList{R("PHM", 1, 1, 1, 1), R("PHM", 1, 2, 1, 2)};
        QTest::newRow("2 John 1; 2 John 2") << "2 John 1; 2 John 2" << QList{R("2JN", 1, 1, 1, 1), R("2JN", 1, 2, 1, 2)};
        QTest::newRow("3 John 1; 3 John 2") << "3 John 1; 3 John 2" << QList{R("3JN", 1, 1, 1, 1), R("3JN", 1, 2, 1, 2)};
        QTest::newRow("one-chapter book, 1; the book again and 1")
            << "Jude 1; Jude 1" << QList{R("JUD", 1, 1, 1, 1), R("JUD", 1, whole, 1, whole)};
        QTest::newRow("one-chapter book, 1, then another one-chapter book")
            << "2 John 1; 3 John 2" << QList{R("2JN", 1, whole, 1, whole), R("3JN", 1, 2, 1, 2)};
        QTest::newRow("one-chapter book, 1, then another book")
            << "Jude 1; Rev 1:1" << QList{R("JUD", 1, whole, 1, whole), R("REV", 1, 1, 1, 1)};
        QTest::newRow("one-chapter book, name only, then a verse")
            << "Jude; 2" << QList{R("JUD", 1, whole, 1, whole), R("JUD", 1, 2, 1, 2)};
        QTest::newRow("one-chapter book, 1, name only, then a verse")
            << "Jude 1, Jude, 2"
            << QList{R("JUD", 1, whole, 1, whole), R("JUD", 1, whole, 1, whole), R("JUD", 1, 2, 1, 2)};
        QTest::newRow("chapters 1 and 2") << "John 1, 2" << QList{R("JHN", 1, whole, 1, whole), R("JHN", 2, whole, 2, whole)};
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
        QTest::newRow("one-chapter book, 1 and a verse") << "jude 1, 2" << "Jude 1, 2";
        QTest::newRow("one-chapter book, 1 and verses") << "jude 1, 3-5" << "Jude 1, 3–5";
        QTest::newRow("one-chapter book, 1; a verse") << "jude 1; 3" << "Jude 1, 3";
        QTest::newRow("one-chapter book, 1; the book again and a verse") << "jude 1; jude 3" << "Jude 1, 3";
        QTest::newRow("one-chapter book, verse 1 after another verse") << "jude 2, 1" << "Jude 2, 1";
        QTest::newRow("one-chapter book, whole, then 1 and a verse") << "jude; 1, 2" << "Jude; 1, 2";
        QTest::newRow("one-chapter book, verse 1, then another book") << "jude 1:1; rev 1:1" << "Jude 1:1; Revelation 1:1";
        QTest::newRow("one-chapter book, verse 1, then the whole book") << "jude 1:1; jude" << "Jude 1:1; Jude";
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

    // #206: what an operator types, read once for the add menu, search and the Reading tab.
    void readsWhatTheOperatorTyped_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("display");
        QTest::addColumn<QString>("error");
        QTest::newRow("a reference") << "  rom 8:28-39 " << "Romans 8:28–39" << "";
        QTest::newRow("nothing") << "   " << "" << "Type a reference";
        QTest::newRow("two books") << "Ju 3" << "" << "Judges or Jude";
    }

    void readsWhatTheOperatorTyped()
    {
        QFETCH(QString, typed);
        QFETCH(QString, display);
        QFETCH(QString, error);
        const ReadReference read = readReference(typed);
        QCOMPARE(read.written, typed.trimmed());
        QCOMPARE(read.display, display);
        QCOMPARE(read.ok(), error.isEmpty());
        QVERIFY2(read.error.contains(error), qPrintable(read.error));
        QCOMPARE(read.ranges.isEmpty(), !read.ok());
    }

    // #637: a translation's abbreviation typed after the reference, in any case, with or without parentheses.
    void readsATranslationTypedAfterTheReference_data()
    {
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("written");
        QTest::addColumn<QString>("translation");
        QTest::addColumn<bool>("reads");
        QTest::newRow("bare") << "John 3:16 BSB" << "John 3:16" << "BSB" << true;
        QTest::newRow("in parentheses, small letters") << " john 3:16 (bsb) " << "john 3:16" << "BSB" << true;
        QTest::newRow("parentheses with no space before") << "John 3:16(BSB)" << "John 3:16" << "BSB" << true;
        QTest::newRow("a pasted non-breaking space") << QStringLiteral("John 3:16\u00a0BSB") << "John 3:16" << "BSB" << true;
        QTest::newRow("a chapter") << "Ps 23 kjv" << "Ps 23" << "KJV" << true;
        QTest::newRow("more than one range") << "John 3:16; Rom 8:28-30 bsb" << "John 3:16; Rom 8:28-30" << "BSB" << true;
        QTest::newRow("an abbreviation with a space") << "John 3:16 niv 84" << "John 3:16" << "NIV 84" << true;
        QTest::newRow("none typed") << "John 3:16" << "John 3:16" << "" << true;
        // The text can be read without removing anything, so it doesn't change.
        QTest::newRow("an abbreviation that is a book") << "John 3:16; Jude" << "John 3:16; Jude" << "" << true;
        QTest::newRow("not a translation here") << "John 3:16 NLT" << "John 3:16 NLT" << "" << false;
        QTest::newRow("half typed") << "John 3:16 BS" << "John 3:16 BS" << "" << false;
        QTest::newRow("joined to the verse") << "John 3:16BSB" << "John 3:16BSB" << "" << false;
        QTest::newRow("a parenthesis left open") << "John 3:16 (BSB" << "John 3:16 (BSB" << "" << false;
        QTest::newRow("a book alone") << "John BSB" << "John BSB" << "" << false;
        QTest::newRow("a song's title") << "Amazing Grace BSB" << "Amazing Grace BSB" << "" << false;
        QTest::newRow("only the abbreviation") << "BSB" << "BSB" << "" << false;
        QTest::newRow("nothing") << " " << "" << "" << false;
    }

    void readsATranslationTypedAfterTheReference()
    {
        QFETCH(QString, typed);
        QFETCH(QString, written);
        QFETCH(QString, translation);
        QFETCH(bool, reads);
        const TranslatedReference found = readReference(typed, {"KJV", "BSB", "84", "NIV 84", "Jude"});
        QCOMPARE(found.read.written, written);
        QCOMPARE(found.translation, translation);
        QCOMPARE(found.read.ok(), reads);
        if (!reads)   // what the operator is told is what it was without the translations
            QCOMPARE(found.read.error, readReference(typed).error);
        QVERIFY(readReference("John 3:16 (BSB)", {}).translation.isEmpty());
    }

    // #255: the one edit ServiceList and the re-import property test both make.
    void changingAReadingsReference_data()
    {
        QTest::addColumn<QString>("body");
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("typed");
        QTest::addColumn<QString>("newBody");
        QTest::addColumn<QString>("newTitle");
        QTest::newRow("title was the reference") << "John 3:16" << "John 3:16" << "rom 8:28" << "rom 8:28" << "Romans 8:28";
        QTest::newRow("title was its display form") << "jn 3:16" << "John 3:16" << "rom 8:28" << "rom 8:28" << "Romans 8:28";
        QTest::newRow("title was a reference that can't be read") << "John 3:18-16" << "John 3:18-16" << "rom 8:28" << "rom 8:28" << "Romans 8:28";
        QTest::newRow("title names the same verses another way") << "John 3:16" << "Jn 3:16" << "rom 8:28" << "rom 8:28" << "Romans 8:28";
        QTest::newRow("title lists the verses the body gives as a range") << "John 3:16-17" << "Jn 3:16, 17" << "rom 8:28" << "rom 8:28" << "Romans 8:28";   // #297
        QTest::newRow("title names other verses") << "John 3:16" << "John 3:17" << "rom 8:28" << "rom 8:28" << "John 3:17";
        QTest::newRow("title can't be read") << "John 3:16" << "Jn 3:16 (NIV)" << "rom 8:28" << "rom 8:28" << "Jn 3:16 (NIV)";
        QTest::newRow("no title") << "John 3:16" << " " << "rom 8:28" << "rom 8:28" << "Romans 8:28";
        QTest::newRow("a title the operator wrote") << "John 3:16" << "Gospel reading" << "rom 8:28" << "rom 8:28" << "Gospel reading";
        QTest::newRow("body-less") << "" << "John 3:16" << "  rom 8:28 " << "rom 8:28" << "Romans 8:28";
    }

    void changingAReadingsReference()
    {
        QFETCH(QString, body);
        QFETCH(QString, title);
        QFETCH(QString, typed);
        QFETCH(QString, newBody);
        QFETCH(QString, newTitle);
        ServiceItem item;
        item.kind = ServiceItem::Kind::Scripture;
        item.body = body;
        item.title = title;
        setReadingReference(item, readReference(typed));
        QCOMPARE(item.body, newBody);
        QCOMPARE(item.title, newTitle);
    }

    void changingAReadingsReferenceClearsBreaksOnlyForOtherVerses()
    {
        ServiceItem item;
        item.kind = ServiceItem::Kind::Scripture;
        item.body = "John 3:16-18";
        QVERIFY(itempassage::setBreak(item.passage, "JHN.3.17", SlideBreak::Before));
        setReadingReference(item, readReference("Jn 3:16–18"));
        QCOMPARE(itempassage::breaks(item.passage).size(), 1);
        setReadingReference(item, readReference("Jn 3:16, 17, 18"));   // #297: the same verses, listed
        QCOMPARE(itempassage::breaks(item.passage).size(), 1);
        setReadingReference(item, readReference("John 4:16-18"));
        QVERIFY(itempassage::breaks(item.passage).isEmpty());
    }

    // The old reference of a body-less reading is its title, read before the title follows.
    void aBodylessReadingsOldReferenceIsItsTitle()
    {
        ServiceItem item;
        item.kind = ServiceItem::Kind::Scripture;
        item.title = "John 3:16-18";
        QVERIFY(itempassage::setBreak(item.passage, "JHN.3.17", SlideBreak::Before));
        item.passage["pasted"] = QJsonObject{{"NLT", QJsonObject{{"text", "16 For God so loved"}}}};   // before #210
        setReadingReference(item, readReference("John 4:1"));
        QVERIFY(itempassage::breaks(item.passage).isEmpty());
        QCOMPARE(itempassage::pastedFor(item.passage, "NLT"), QStringLiteral("John 3:16-18"));
    }

    // #206: what a reading stores in ServiceItem::passage, read and written in one place.
    void anEmptyPassageIsTheDefaults()
    {
        const QJsonObject empty;
        QVERIFY(itempassage::translations(empty).isEmpty());   // the church's default
        QCOMPARE(itempassage::layout(empty), PassageLayout::Single);
        QVERIFY(itempassage::pastedTranslations(empty).isEmpty());
        QVERIFY(itempassage::breaks(empty).isEmpty());
    }

    void aPassageRoundTripsEveryKey()
    {
        QJsonObject p;
        itempassage::setTranslations(p, {"KJV", "WEB"});
        itempassage::setLayout(p, PassageLayout::SideBySide);
        QVERIFY(itempassage::setPastedText(p, "NLT", "16 For God so loved", "John 3:16").isEmpty());
        itempassage::setBreak(p, "JHN.3.17", SlideBreak::Before);
        itempassage::setBreak(p, "JHN.3.18", SlideBreak::NotBefore);

        // The stored shape the other slices (#207, #209) read.
        const QJsonObject expected{
            {"translations", QJsonArray{"KJV", "WEB"}},
            {"layout", "side_by_side"},
            {"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God so loved"}, {"for", "John 3:16"}}}}},
            {"breaks", QJsonObject{{"JHN.3.17", "before"}, {"JHN.3.18", "not_before"}}},
        };
        QCOMPARE(p, expected);

        QCOMPARE(itempassage::translations(p), (QStringList{"KJV", "WEB"}));
        QCOMPARE(itempassage::layout(p), PassageLayout::SideBySide);
        QCOMPARE(itempassage::pastedText(p, "NLT"), QStringLiteral("16 For God so loved"));
        QCOMPARE(itempassage::pastedTranslations(p), QStringList{"NLT"});
        const QHash<QString, SlideBreak> breaks{{"JHN.3.17", SlideBreak::Before}, {"JHN.3.18", SlideBreak::NotBefore}};
        QCOMPARE(itempassage::breaks(p), breaks);

        // Clearing a value takes its key out, so a reading back at the defaults is {}.
        itempassage::setTranslations(p, {});
        itempassage::setLayout(p, PassageLayout::Single);
        QVERIFY(itempassage::setPastedText(p, "NLT", {}, "John 3:16").isEmpty());
        itempassage::setBreak(p, "JHN.3.17", std::nullopt);
        itempassage::clearBreaks(p);
        QCOMPARE(p, QJsonObject());
    }

    // #210: whatever is written, two references are the same when they name the same verses.
    void referencesAreTheSameVersesWhenTheyReadAlike()
    {
        QVERIFY(sameVerses("John 3:16-18", "Jn 3:16–18"));
        QVERIFY(sameVerses("Psalm 23", "ps 23"));
        QVERIFY(!sameVerses("John 3:16", "John 4:16"));
        QVERIFY(!sameVerses("John 3:16", "Romans 3:16"));
        QVERIFY(!sameVerses("John 3:18-16", "John 3:18-16"));   // can't be read: never the same
        QVERIFY(!sameVerses("John 3:16", ""));
    }

    // #297: verses listed one by one are the same as the range they make.
    void aVerseListIsTheSameAsTheRangeItMakes()
    {
        QVERIFY(sameVerses("Jn 3:16, 17", "John 3:16-17"));
        QVERIFY(sameVerses("John 3:14-15, 16-18", "John 3:14-18"));
        QVERIFY(!sameVerses("Jn 3:16, 18", "John 3:16-18"));   // 17 isn't named
    }

    // #311: in a one-chapter book, a "1" followed by more verses is verse 1, not the whole book.
    void aOneChapterVerseListStartingAtOneIsNotTheWholeBook()
    {
        QVERIFY(sameVerses("Jude 1, 2", "Jude 1-2"));
        QVERIFY(!sameVerses("Jude 1, 2", "Jude"));
        QVERIFY(sameVerses("Philemon 1, 2, 3", "Phm 1-3"));
        QVERIFY(sameVerses("Jude 1", "Jude"));
        QVERIFY(sameVerses("Jude 1; Jude 3", "Jude 1, 3"));   // #326
        QVERIFY(!sameVerses("John 1, 2", "John 1:1-2"));   // chapters 1 and 2
        QVERIFY(sameVerses("John 1, 2", "John 1-2"));
    }

    void overlappingRangesAreTheSameAsTheRangeTheyCover()
    {
        QVERIFY(sameVerses("John 3:16-18; 3:17-20", "John 3:16-20"));
        QVERIFY(sameVerses("John 3:16-20, 18", "John 3:16-20"));
        QVERIFY(sameVerses("Psalm 23; 23:4", "Psalm 23"));
        QVERIFY(sameVerses("John 3:16, 16", "John 3:16"));
        QVERIFY(sameVerses("John 3:16-17; 3:16-20", "John 3:16-20"));
    }

    // The parser doesn't know a chapter's last verse, because it depends on the translation.
    void rangesJoinAcrossAChapterOnlyWhereTheyMeet()
    {
        QVERIFY(sameVerses("John 3:16-4:2; 4:1-5", "John 3:16-4:5"));
        QVERIFY(sameVerses("Ps 23; 24", "Psalms 23-24"));
        QVERIFY(sameVerses("John 3; 4:1-5", "John 3:1-4:5"));   // every chapter starts at verse 1
        QVERIFY(!sameVerses("John 3:36; 4:1", "John 3:36-4:1"));
        QVERIFY(!sameVerses("Psalm 23:1-6", "Psalm 23"));
    }

    void versesStillDifferInOtherBooksChaptersOrOrder()
    {
        QVERIFY(!sameVerses("John 3:16; Romans 3:17", "John 3:16-17"));
        QVERIFY(!sameVerses("John 3:16; 4:17", "John 3:16-17"));
        QVERIFY(!sameVerses("Jn 3:16, 17", "John 4:16-17"));
        QVERIFY(!sameVerses("Jn 3:17, 16", "John 3:16-17"));   // slides show them in the order written
        QVERIFY(!sameVerses("John 3:17-18; 3:16", "John 3:17-18"));
    }

    // #210: pasted text is for the verses the reading named when it was pasted. Verse numbers
    // alone can't tell John 3:16 from John 4:16, so it fits only while the reading names them.
    void pastedTextFitsOnlyTheVersesItWasPastedFor()
    {
        QJsonObject p;
        QVERIFY(itempassage::setPastedText(p, "NLT", "16 For God so loved", " John 3:16 ").isEmpty());
        QCOMPARE(itempassage::pastedFor(p, "nlt"), QStringLiteral("John 3:16"));
        QCOMPARE(p.value("pasted").toObject().value("NLT").toObject().value("for").toString(), QStringLiteral("John 3:16"));
        QVERIFY(itempassage::pastedFits(p, "NLT", "John 3:16"));
        QVERIFY(itempassage::pastedFits(p, "NLT", "Jn 3.16"));     // the same verses
        QVERIFY(!itempassage::pastedFits(p, "NLT", "John 4:16"));
        QVERIFY(!itempassage::pastedFits(p, "NLT", "Romans 3:16"));
        QVERIFY(!itempassage::pastedFits(p, "NLT", ""));
        QVERIFY(!itempassage::pastedFits(p, "ESV", "John 3:16"));  // nothing pasted

        // Pasted again for another reference: it's for that one now.
        QVERIFY(itempassage::setPastedText(p, "NLT", "17 For God sent not", "John 3:17").isEmpty());
        QVERIFY(itempassage::pastedFits(p, "NLT", "John 3:17"));
        QVERIFY(!itempassage::pastedFits(p, "NLT", "John 3:16"));

        // #297: when pasted for a range, it also fits the same verses listed one by one.
        QVERIFY(itempassage::setPastedText(p, "NLT", "16 For God so loved 17 For God sent not", "John 3:16-17").isEmpty());
        QVERIFY(itempassage::pastedFits(p, "NLT", "Jn 3:16, 17"));

        // #311: this text is pasted for verses 1 and 2 of a one-chapter book, so it doesn't fit the whole book.
        QVERIFY(itempassage::setPastedText(p, "NLT", "1 Jude, a servant 2 Mercy", "Jude 1-2").isEmpty());
        QVERIFY(itempassage::pastedFits(p, "NLT", "Jude 1, 2"));
        QVERIFY(!itempassage::pastedFits(p, "NLT", "Jude"));

        // Stored before #210 recorded it: taken as for the reading's reference.
        const QJsonObject older{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God"}}}}}};
        QCOMPARE(itempassage::pastedFor(older, "NLT"), QString());
        QVERIFY(itempassage::pastedFits(older, "NLT", "John 4:16"));
    }

    // #210: a reading's reference now names other verses, so its moved breaks name the old
    // ones; its pasted text is never touched.
    void aReferenceForOtherVersesResetsBreaksAndSaysWhatTextNoLongerFits()
    {
        QJsonObject p;
        itempassage::setTranslations(p, {"KJV", "NLT"});
        QVERIFY(itempassage::setPastedText(p, "NLT", "16 For God so loved", "John 3:16").isEmpty());
        QVERIFY(itempassage::setPastedText(p, "ESV", "16 For God so loved", "John 3:16").isEmpty());
        itempassage::setBreak(p, "JHN.3.16", SlideBreak::Before);

        // The same verses written another way change nothing.
        QJsonObject same = p;
        const itempassage::ReferenceChange none = itempassage::referenceChanged(same, "John 3:16", "Jn 3.16");
        QCOMPARE(same, p);
        QVERIFY(none.pastedForOtherVerses.isEmpty());
        QVERIFY(!none.breaksReset);

        QJsonObject was = p;
        const itempassage::ReferenceChange c = itempassage::referenceChanged(p, "John 3:16", "John 4:16");
        QCOMPARE(c.pastedForOtherVerses, (QStringList{"ESV", "NLT"}));
        QVERIFY(c.breaksReset);
        QVERIFY(itempassage::breaks(p).isEmpty());
        itempassage::clearBreaks(was);
        QCOMPARE(p, was);   // pasted text, translations: as they were

        // Back at the verses it was pasted for: it fits, so nothing to say of it.
        QVERIFY(itempassage::referenceChanged(p, "John 4:16", "Jn 3:16").pastedForOtherVerses.isEmpty());

        // Pasted before #210 recorded what for: it was for the reference it had until now.
        QJsonObject older{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God"}}}}}};
        QCOMPARE(itempassage::referenceChanged(older, "John 3:16", "John 4:16").pastedForOtherVerses, QStringList{"NLT"});
        QCOMPARE(itempassage::pastedFor(older, "NLT"), QStringLiteral("John 3:16"));
        QVERIFY(!itempassage::pastedFits(older, "NLT", "John 4:16"));
        // ...and when that can't be read, nothing says which verses it was for: it fits none.
        QJsonObject unread{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God"}}}}}};
        itempassage::referenceChanged(unread, "", "John 4:16");
        QCOMPARE(itempassage::pastedFor(unread, "NLT"), QStringLiteral("an earlier reference"));
        QVERIFY(!itempassage::pastedFits(unread, "NLT", "John 4:16"));
        QJsonObject tbd{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God"}}}}}};
        itempassage::referenceChanged(tbd, "TBD", "John 3:16");
        QVERIFY(!itempassage::pastedFits(tbd, "NLT", "John 3:16"));

        QJsonObject empty;
        itempassage::referenceChanged(empty, "John 3:16", "John 4:16");
        QCOMPARE(empty, QJsonObject());
        QJsonObject handEdited{{"pasted", "not an object"}};
        itempassage::referenceChanged(handEdited, "John 3:16", "John 4:16");
        QCOMPARE(handEdited, (QJsonObject{{"pasted", "not an object"}}));
    }

    // Covers #447. Text pasted before #210 records the reference it had, even when the new reference
    // names the same verses. Its repeated verses from an overlapping reference then still match
    // after the reference merges, as they do for text pasted after #210 (#331).
    void textFromBefore210RecordsItsReferenceForTheSameVerses()
    {
        QJsonObject older{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God"}}}}}};
        itempassage::setBreak(older, "JHN.3.17", SlideBreak::Before);
        const itempassage::ReferenceChange merged =
            itempassage::referenceChanged(older, "John 3:16-18; 3:17-20 ", "John 3:16-20");
        QCOMPARE(itempassage::pastedFor(older, "NLT"), QStringLiteral("John 3:16-18; 3:17-20"));
        QCOMPARE(itempassage::pastedAgainst(older, "NLT", "John 3:16-20"), QStringLiteral("John 3:16-18; 3:17-20"));
        QVERIFY(merged.pastedForOtherVerses.isEmpty());
        QVERIFY(!merged.breaksReset);
        QCOMPARE(itempassage::breaks(older).size(), 1);   // same verses: breaks stay

        QJsonObject respelled{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God"}}}}}};
        itempassage::referenceChanged(respelled, "John 3:16", "Jn 3.16");
        QCOMPARE(itempassage::pastedFor(respelled, "NLT"), QStringLiteral("John 3:16"));
        QVERIFY(itempassage::pastedFits(respelled, "NLT", "Jn 3.16"));
    }

    // Stored by an older or newer Visualis, or edited by hand: what can't be read is the default.
    void aPassageReadsWhatItCan()
    {
        const QJsonObject p{
            {"translations", QJsonArray{"KJV", 3, "", "kjv", "WEB"}},
            {"layout", "diagonal"},
            {"pasted", QJsonObject{{"NLT", "not an object"}, {"ESV", QJsonObject{{"text", "ok"}}}}},
            {"breaks", QJsonObject{{"JHN.3.17", "sideways"}, {"JHN.3.18", "before"}}},
            {"future", true},
        };
        QCOMPARE(itempassage::translations(p), (QStringList{"KJV", "WEB"}));   // once each, ignoring case
        QCOMPARE(itempassage::layout(p), PassageLayout::Single);
        QCOMPARE(itempassage::pastedTranslations(p), QStringList{"ESV"});
        QCOMPARE(itempassage::breaks(p), (QHash<QString, SlideBreak>{{"JHN.3.18", SlideBreak::Before}}));

        // An edit keeps the keys it doesn't know.
        QJsonObject edited = p;
        itempassage::setLayout(edited, PassageLayout::Alternating);
        QCOMPARE(edited.value("future"), QJsonValue(true));
        QCOMPARE(edited.value("layout"), QJsonValue("alternating"));
    }

    // #417: the template whose reference region draws the reading's reference. With none, the verse template draws it.
    void aPassageKeepsItsReferenceTemplate()
    {
        QVERIFY(itempassage::referenceTemplate({}).isNull());

        QJsonObject p{{"future", true}};
        const QUuid chosen = QUuid::fromString(QStringLiteral("6f1c9a4e-2b1d-4e8a-9c3f-0a1b2c3d4e5f"));
        itempassage::setReferenceTemplate(p, chosen);
        QCOMPARE(p, (QJsonObject{{"future", true}, {"referenceTemplate", "6f1c9a4e-2b1d-4e8a-9c3f-0a1b2c3d4e5f"}}));
        QCOMPARE(itempassage::referenceTemplate(p), chosen);

        itempassage::setReferenceTemplate(p, {});
        QCOMPARE(p, (QJsonObject{{"future", true}}));

        // A value that isn't a uuid, from a hand edit or another build, reads as none.
        QVERIFY(itempassage::referenceTemplate(QJsonObject{{"referenceTemplate", "lower left"}}).isNull());
        QVERIFY(itempassage::referenceTemplate(QJsonObject{{"referenceTemplate", 7}}).isNull());
    }

    // The Reading tab's picker: one translation in the single layout, several in the others.
    void choosingATranslation()
    {
        QJsonObject p;
        itempassage::chooseTranslation(p, "WEB", true, "KJV");
        QCOMPARE(itempassage::translations(p), QStringList{"WEB"});
        itempassage::chooseTranslation(p, "BSB", true, "KJV");
        QCOMPARE(itempassage::translations(p), QStringList{"BSB"});   // replaces it
        itempassage::chooseTranslation(p, "BSB", false, "KJV");
        QCOMPARE(itempassage::translations(p), QStringList{"BSB"});   // one always shows

        QJsonObject several;
        itempassage::setLayout(several, PassageLayout::SideBySide);
        itempassage::chooseTranslation(several, "WEB", true, "KJV");
        QCOMPARE(itempassage::translations(several), (QStringList{"KJV", "WEB"}));   // beside the default it showed
        itempassage::chooseTranslation(several, "web", true, "KJV");
        QCOMPARE(itempassage::translations(several), (QStringList{"KJV", "WEB"}));
        itempassage::chooseTranslation(several, "KJV", false, "KJV");
        itempassage::chooseTranslation(several, "WEB", false, "KJV");
        QVERIFY(itempassage::translations(several).isEmpty());   // the church's default again
    }

    void layoutNames_data()
    {
        QTest::addColumn<int>("layout");
        QTest::addColumn<QString>("name");
        QTest::newRow("single") << int(PassageLayout::Single) << "single";
        QTest::newRow("side by side") << int(PassageLayout::SideBySide) << "side_by_side";
        QTest::newRow("alternating") << int(PassageLayout::Alternating) << "alternating";
    }

    void layoutNames()
    {
        QFETCH(int, layout);
        QFETCH(QString, name);
        QCOMPARE(itempassage::layoutName(PassageLayout(layout)), name);
        QCOMPARE(itempassage::layoutFromName(name), std::optional(PassageLayout(layout)));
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

    // #206: the breaks the operator moved are the reading's, and survive each expansion.
    void theReadingsMovedBreaksAreKept()
    {
        FakeSource source;
        source.passages["KJV"] = john3();
        ServiceItem reading = item("John 3:16-18");
        itempassage::setBreak(reading.passage, "JHN.3.17", SlideBreak::Before);
        const ScriptureExpansion e = expandScripture(reading, source, {{"KJV", "KJV"}}, {}, noShrinkStyle(), twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups.size(), 3);
        QCOMPARE(e.song->groups[1].label, QStringLiteral("John 3:17"));
    }

    // What Reflow mode lists: each verse, where it shows, and whether it starts a slide.
    void anExpansionSaysWhatItShows()
    {
        FakeSource source;
        source.passages["BSB"] = john3();
        const ScriptureExpansion e = expandScripture(item("John 3:16-18"), source, {{"ESV", "ESV"}, {"BSB", "BSB"}}, {},
                                                     noShrinkStyle(), twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.translations, QStringList{"BSB"});
        QCOMPARE(e.verses.size(), 3);
        QCOMPARE(e.verses[0], (ReadingVerse{"JHN.3.16", "16", "For God so loved", 0, true, false, {"JHN", 3, 16, 3, 16}}));
        QCOMPARE(e.verses[1], (ReadingVerse{"JHN.3.17", "17", "For God sent", 0, false, false, {"JHN", 3, 17, 3, 17}}));
        QCOMPARE(e.verses[2], (ReadingVerse{"JHN.3.18", "18", "He that believeth on him is not Lord", 1, true, false, {"JHN", 3, 18, 3, 18}}));
    }

    // A verse cut across slides is listed once, on the slide it starts on.
    // A slide that starts with the rest of a cut verse is listed too (review #233), marked
    // continued, so every slide has a row to head it and none is skipped.
    void aCutVerseStartsItsLaterSlides()
    {
        FakeSource source;
        source.passages["KJV"] = {Verse{"JHN", 3, 16, 16, false, "Aaaa bbbb. Cccc dddd.", "Aaaa bbbb. Cccc dddd.", false},
                                  Verse{"JHN", 3, 17, 17, false, "Eeee.", "Eeee.", false}};
        const BudgetTextMeasure narrow(14, 1, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:16-17"), source, {{"KJV", "KJV"}}, {}, noShrinkStyle(),
                                                     narrow);
        QVERIFY(e.song);
        QList<int> slidesStarted;
        for (const ReadingVerse &v : e.verses)
            if (v.startsSlide)
                slidesStarted << v.slide;
        QList<int> every;
        for (int i = 0; i < e.song->groups.size(); ++i)
            every << i;
        QCOMPARE(slidesStarted, every);
        QCOMPARE(e.verses[0], (ReadingVerse{"JHN.3.16", "16", "Aaaa bbbb.", 0, true, false, {"JHN", 3, 16, 3, 16}}));
        QCOMPARE(e.verses[1], (ReadingVerse{"JHN.3.16", "16", "Cccc dddd.", 1, true, true, {"JHN", 3, 16, 3, 16}}));
        QCOMPARE(e.verses.last().id, QStringLiteral("JHN.3.17"));
    }

    // #206 review: what a reading stores is capped, so one passage can't make the live journal
    // too big to read back after a crash.
    void aPassageIsCapped()
    {
        QJsonObject p;
        QVERIFY(itempassage::setPastedText(p, "NLT", QString(itempassage::kMaxPastedLength, u'a'), "John 3:16").isEmpty());
        QVERIFY(!itempassage::setPastedText(p, "ESV", QString(itempassage::kMaxPastedLength + 1, u'a'), "John 3:16").isEmpty());
        QCOMPARE(itempassage::pastedTranslations(p), QStringList{"NLT"});
        for (int i = 1; i < itempassage::kMaxPastedTranslations; ++i)
            QVERIFY(itempassage::setPastedText(p, QStringLiteral("T%1").arg(i), "x", "John 3:16").isEmpty());
        QVERIFY(!itempassage::setPastedText(p, "ONEMORE", "x", "John 3:16").isEmpty());
        QVERIFY(itempassage::setPastedText(p, "NLT", "replaced", "John 3:16").isEmpty());   // replacing one is fine

        QJsonObject b;
        for (int i = 0; i < itempassage::kMaxBreaks; ++i)
            QVERIFY(itempassage::setBreak(b, QStringLiteral("PSA.119.%1").arg(i), SlideBreak::Before));
        QVERIFY(!itempassage::setBreak(b, "PSA.120.1", SlideBreak::Before));
        QVERIFY(itempassage::setBreak(b, "PSA.119.3", SlideBreak::NotBefore));   // changing one is fine
        QVERIFY(itempassage::setBreak(b, "PSA.119.3", std::nullopt));
    }

    // Read from a file or the journal: what's over the caps is dropped, and said.
    void aPassageOverTheCapsIsTrimmed()
    {
        QJsonObject pasted;
        for (int i = 0; i <= itempassage::kMaxPastedTranslations; ++i)
            pasted.insert(QStringLiteral("T%1").arg(i), QJsonObject{{"text", "x"}});
        pasted.insert("BIG", QJsonObject{{"text", QString(itempassage::kMaxPastedLength + 1, u'a')}});
        QJsonObject breaks;
        for (int i = 0; i <= itempassage::kMaxBreaks; ++i)
            breaks.insert(QStringLiteral("PSA.119.%1").arg(i), "before");
        QJsonObject p{{"pasted", pasted}, {"breaks", breaks}, {"layout", "alternating"}};

        const QStringList warnings = itempassage::trimToLimits(p);
        QCOMPARE(warnings.size(), 3);   // the big one, the translations past the cap, the breaks
        QVERIFY(!itempassage::pastedTranslations(p).contains("BIG"));
        QCOMPARE(itempassage::pastedTranslations(p).size(), itempassage::kMaxPastedTranslations);
        QCOMPARE(itempassage::breaks(p).size(), itempassage::kMaxBreaks);
        QCOMPARE(p.value("layout"), QJsonValue("alternating"));
        QVERIFY(itempassage::trimToLimits(p).isEmpty());   // within the caps now
    }

    // Review #233: a hand-edited file with "nlt" and "NLT" has one translation, and a key in
    // another case takes capitals.
    void pastedKeysInAnotherCaseAreOneTranslation()
    {
        QJsonObject p{{"pasted", QJsonObject{{"nlt", QJsonObject{{"text", "lower"}}},
                                             {"NLT", QJsonObject{{"text", "upper"}}},
                                             {"web", QJsonObject{{"text", "16 For God"}}}}}};
        QCOMPARE(itempassage::pastedTranslations(p), (QStringList{"NLT", "WEB"}));
        const QStringList warnings = itempassage::trimToLimits(p);
        QCOMPARE(warnings.size(), 1);
        QVERIFY2(warnings[0].contains("nlt"), qPrintable(warnings[0]));
        QCOMPARE(p.value("pasted").toObject().keys(), (QStringList{"NLT", "WEB"}));
        QCOMPARE(itempassage::pastedText(p, "nlt"), QStringLiteral("upper"));
        QCOMPARE(itempassage::pastedText(p, "WEB"), QStringLiteral("16 For God"));
    }

    // A translation's pasted text is found whatever case its abbreviation was written in.
    void pastedTextIgnoresCase()
    {
        QJsonObject p;
        QVERIFY(itempassage::setPastedText(p, "nlt", "16 For God", "John 3:16").isEmpty());
        QCOMPARE(itempassage::pastedText(p, "NLT"), QStringLiteral("16 For God"));
        QCOMPARE(itempassage::pastedTranslations(p), QStringList{"NLT"});
        QVERIFY(itempassage::setPastedText(p, "Nlt", {}, "John 3:16").isEmpty());
        QCOMPARE(p, QJsonObject());
    }

    // #444: the paste dialog lets the user save text pasted for an overlapping reference again,
    // unchanged, after the reference merges. The text stays for the reference it was pasted for,
    // and its repeated verses are parsed against that reference.
    void pastedTextSavedAgainUnchangedKeepsItsReference()
    {
        const QString text = QStringLiteral("16 For God 17 For God sent 18 He that 17 For God sent 18 He that 19 And this "
                                            "20 For every one");
        QJsonObject p;
        QVERIFY(itempassage::setPastedText(p, "NLT", text, "John 3:16-18; 3:17-20").isEmpty());
        QVERIFY(itempassage::setPastedText(p, "nlt", text, "John 3:16-20").isEmpty());
        QCOMPARE(itempassage::pastedFor(p, "NLT"), QStringLiteral("John 3:16-18; 3:17-20"));

        // Edited text is recorded as pasted for the current reference.
        QVERIFY(itempassage::setPastedText(p, "NLT", text + " that doeth evil", "John 3:16-20").isEmpty());
        QCOMPARE(itempassage::pastedFor(p, "NLT"), QStringLiteral("John 3:16-20"));

        // Unchanged text for other verses is recorded as pasted for the new verses.
        QVERIFY(itempassage::setPastedText(p, "NLT", text + " that doeth evil", "John 4:16-20").isEmpty());
        QCOMPARE(itempassage::pastedFor(p, "NLT"), QStringLiteral("John 4:16-20"));

        // Text from before #210, saved again unchanged, records the reference it's saved with.
        QJsonObject older{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God"}}}}}};
        QVERIFY(itempassage::setPastedText(older, "NLT", "16 For God", "John 3:16").isEmpty());
        QCOMPARE(itempassage::pastedFor(older, "NLT"), QStringLiteral("John 3:16"));
    }

    // #444: what pasted text is parsed against. Text pasted since #210 uses the reference it was
    // pasted for, and text from before #210 uses the reading's reference. Text that doesn't fit or
    // isn't there gets no reference.
    void pastedTextIsReadAgainstTheReferenceItWasPastedFor()
    {
        QJsonObject p;
        QVERIFY(itempassage::pastedAgainst(p, "NLT", "John 3:16-20").isEmpty());
        QVERIFY(itempassage::setPastedText(p, "NLT", "16 For God", "John 3:16-18; 3:17-20").isEmpty());
        QCOMPARE(itempassage::pastedAgainst(p, "nlt", "John 3:16-20"), QStringLiteral("John 3:16-18; 3:17-20"));
        QVERIFY(itempassage::pastedAgainst(p, "NLT", "John 4:16-20").isEmpty());

        const QJsonObject older{{"pasted", QJsonObject{{"NLT", QJsonObject{{"text", "16 For God"}}}}}};
        QCOMPARE(itempassage::pastedAgainst(older, "NLT", "John 3:16"), QStringLiteral("John 3:16"));
    }

    // The translations a reading shows: its own choices (the first only, in the single layout),
    // else the church's default, each then the fallback if that can't give the passage.
    void aReadingsTranslations_data()
    {
        using Tried = QList<QStringList>;
        QTest::addColumn<QStringList>("chosen");
        QTest::addColumn<int>("layout");
        QTest::addColumn<Tried>("tried");
        const int single = int(PassageLayout::Single);
        QTest::newRow("the church's default") << QStringList{} << single << Tried{{"KJV", "BSB"}};
        QTest::newRow("its own") << QStringList{"WEB"} << single << Tried{{"WEB", "BSB"}};
        QTest::newRow("its first, in the single layout") << QStringList{"LSV", "WEB"} << single << Tried{{"LSV", "BSB"}};
        QTest::newRow("the fallback once") << QStringList{"bsb"} << single << Tried{{"bsb"}};
        QTest::newRow("each, side by side") << QStringList{"LSV", "WEB"} << int(PassageLayout::SideBySide)
                                            << Tried{{"LSV", "BSB"}, {"WEB", "BSB"}};
        QTest::newRow("each, alternating") << QStringList{"BSB", "KJV"} << int(PassageLayout::Alternating)
                                           << Tried{{"BSB"}, {"KJV", "BSB"}};
        QTest::newRow("the default, side by side") << QStringList{} << int(PassageLayout::SideBySide)
                                                   << Tried{{"KJV", "BSB"}};
    }

    void aReadingsTranslations()
    {
        QFETCH(QStringList, chosen);
        QFETCH(int, layout);
        QFETCH(QList<QStringList>, tried);
        QJsonObject passage;
        itempassage::setTranslations(passage, chosen);
        itempassage::setLayout(passage, PassageLayout(layout));
        QCOMPARE(readingTranslations(passage, "KJV", "BSB"), tried);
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
};

QTEST_GUILESS_MAIN(ScriptureTest)
#include "tst_scripture.moc"
