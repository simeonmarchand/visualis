#include "scripture/passagepaste.h"

#include <QFile>
#include <QtTest>

#include <algorithm>

#ifdef Q_OS_WIN
#include <chrono>
#else
#include <time.h>
#endif

using namespace visualis;

// Fixtures are KJV and WEB text (public domain) laid out as each site lays it out
// (spikes/scripture/paste-samples/NOTES.md). The repo holds no copyrighted Bible text.
namespace {

QString fixture(const QString &name)
{
    QFile f(QStringLiteral(FIXTURES_DIR "/scripture/paste/") + name);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll());
}

QList<VerseRange> ref(const QString &reference)
{
    return parseReference(reference).ranges;
}

// "JHN 3:16" for each verse, in order.
QStringList numbers(const PastedPassage &p)
{
    QStringList out;
    for (const Verse &v : p.passage.verses)
        out << QStringLiteral("%1 %2:%3").arg(v.book).arg(v.chapter).arg(v.verse);
    return out;
}

QString textOf(const PastedPassage &p, int chapter, int verse)
{
    for (const Verse &v : p.passage.verses)
        if (v.chapter == chapter && v.verse == verse)
            return v.text;
    return QStringLiteral("<none>");
}

// Whether a warning holds every one of `parts`.
bool warned(const PastedPassage &p, const QStringList &parts)
{
    for (const QString &w : p.warnings) {
        bool all = true;
        for (const QString &part : parts)
            all = all && w.contains(part);
        if (all)
            return true;
    }
    return false;
}

// The middle value, or the mean of the middle two for an even count.
template <typename T>
double median(QList<T> values)
{
    std::sort(values.begin(), values.end());
    const qsizetype mid = values.size() / 2;
    return values.size() % 2 ? double(values[mid]) : (double(values[mid - 1]) + double(values[mid])) / 2;
}

struct ParseTimes {
    struct Round {
        qint64 fullNs = 0;
        qint64 tenTenthsNs = 0;
        double ratio() const { return double(fullNs) / std::max<qint64>(tenTenthsNs, 1); }
    };
    QList<Round> rounds;

    QList<double> ratios() const
    {
        QList<double> out;
        for (const Round &r : rounds)
            out << r.ratio();
        return out;
    }
    // A linear parse takes the same time for both samples. A quadratic parse takes ten times as
    // long for the full paste.
    bool looksLinear() const { return median(ratios()) < 3; }
    // Enough to tell load from a regression: the spread of the ratios, and the times themselves.
    QString describe() const
    {
        const QList<double> all = ratios();
        QList<qint64> fullNs;
        for (const Round &r : rounds)
            fullNs << r.fullNs;
        QString out = QStringLiteral("the full paste took %1 times as long as its tenth ten times, the median of %2 "
                                     "rounds (%3 to %4); the full paste took %5 ms of CPU time, the median")
                          .arg(median(all), 0, 'f', 2)
                          .arg(rounds.size())
                          .arg(*std::min_element(all.begin(), all.end()), 0, 'f', 2)
                          .arg(*std::max_element(all.begin(), all.end()), 0, 'f', 2)
                          .arg(median(fullNs) / 1e6, 0, 'f', 1);
        if (rounds.size() <= 5) {
            QStringList each;
            for (const Round &r : rounds)
                each << QStringLiteral("%1 ms against %2 ms")
                            .arg(r.fullNs / 1e6, 0, 'f', 1)
                            .arg(r.tenTenthsNs / 1e6, 0, 'f', 1);
            out += QStringLiteral("; each round: ") + each.join(QStringLiteral(", "));
        }
        return out;
    }
};

// Returns the CPU time this thread has used. On Windows, which only compiles the tests, it returns
// wall time instead. Wall time includes the time spent waiting for a CPU on a loaded machine. A
// sample of a few milliseconds doesn't take that wait evenly. A sample that runs past the end of
// the thread's time slice waits for every other runnable program, and the other sample doesn't
// (#334).
qint64 sampleNs()
{
#ifdef Q_OS_WIN
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
#else
    timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return qint64(t.tv_sec) * 1'000'000'000 + t.tv_nsec;
#endif
}

// Measures how long a long paste takes to parse, and how long its first tenth takes to parse
// ten times over. It counts nanoseconds so that a fast parse doesn't round to zero. The test
// compares the two times with each other instead of with a fixed limit, so a loaded or ASan run
// stretches both (#298, docs/benchmarks/2026-12-10-passage-paste-timing.md). It parses the tenth
// ten times so that both samples take about the same time.
// Compares the two samples within each round, and the check takes the median of the rounds. A
// round where the thread ran one sample on a slower core then doesn't count. It runs at least
// three rounds and keeps going until the full paste has run for 300 ms in total.
template <typename Parse>
ParseTimes timeParsing(const QString &full, Parse parse)
{
    const QString tenth = full.left(full.size() / 10);
    auto nsToParse = [&](const QString &text, int times) {
        const qint64 start = sampleNs();
        for (int i = 0; i < times; ++i)
            parse(text);
        return sampleNs() - start;
    };
    ParseTimes times;
    qint64 fullTotalNs = 0;
    for (int round = 0; round < 3 || fullTotalNs < 300'000'000; ++round) {
        ParseTimes::Round r;
        r.tenTenthsNs = nsToParse(tenth, 10);
        r.fullNs = nsToParse(full, 1);
        times.rounds << r;
        fullTotalNs += r.fullNs;
    }
    return times;
}

const QString john316 = QStringLiteral(
    "For God so loved the world, that he gave his only begotten Son, that whosoever believeth in him should not "
    "perish, but have everlasting life.");
const QString john317 = QStringLiteral(
    "For God sent not his Son into the world to condemn the world; but that the world through him might be saved.");
const QString romans828 = QStringLiteral(
    "And we know that all things work together for good to them that love God, to them who are the called according "
    "to his purpose.");

} // namespace

class PassagePasteTest : public QObject
{
    Q_OBJECT

private slots:
    // Bible Gateway: the chapter number stands for verse 1, verses are paragraphs, and the
    // "Read full chapter" link and the credit block come along.
    void bibleGatewayChapterNumberIsVerseOne()
    {
        const PastedPassage p = parsePastedPassage(fixture("biblegateway-kjv-john3.txt"), ref("John 3:1-3"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), (QStringList{"JHN 3:1", "JHN 3:2", "JHN 3:3"}));
        QCOMPARE(textOf(p, 3, 1), QStringLiteral("There was a man of the Pharisees, named Nicodemus, a ruler of the Jews:"));
        QVERIFY(textOf(p, 3, 3).startsWith("Jesus answered and said unto him"));
        QVERIFY(textOf(p, 3, 3).endsWith("he cannot see the kingdom of God."));
        QVERIFY(p.passage.verses[1].paragraph);
        QCOMPARE(p.passage.ranges, ref("John 3:1-3"));
        QVERIFY(warned(p, {"Read full chapter"}));
        QVERIFY(warned(p, {"King James Version (KJV)"}));
        QVERIFY(warned(p, {"Public Domain"}));
    }

    // Footnote letters come out of the verse and the footnotes section is dropped, each
    // reported. Verses run inline inside a paragraph.
    void bibleGatewayFootnotesAreDroppedAndReported()
    {
        const PastedPassage p = parsePastedPassage(fixture("biblegateway-web-romans8.txt"), ref("Rom 8:26-30"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), (QStringList{"ROM 8:26", "ROM 8:27", "ROM 8:28", "ROM 8:29", "ROM 8:30"}));
        QVERIFY(textOf(p, 8, 29).endsWith("that he might be the firstborn among many brothers."));
        QVERIFY(warned(p, {"[a]", "Romans 8:29"}));
        QVERIFY(warned(p, {"8:29 The word for"}));
        QVERIFY(!p.passage.verses[1].paragraph);   // 27 follows 26 in the same paragraph
        QVERIFY(p.passage.verses[2].paragraph);    // 28 starts one
        QVERIFY(warned(p, {"World English Bible (WEB)"}));
        QVERIFY(warned(p, {"by Public Domain"}));
    }

    // Headings, the title block and cross-reference letters are dropped, each reported.
    void headingsAndCrossReferencesAreDroppedAndReported()
    {
        const PastedPassage p = parsePastedPassage(fixture("biblegateway-headings-kjv-matthew5.txt"), ref("Matt 5:1-4"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), (QStringList{"MAT 5:1", "MAT 5:2", "MAT 5:3", "MAT 5:4"}));
        QCOMPARE(textOf(p, 5, 2), QStringLiteral("And he opened his mouth, and taught them, saying,"));
        QCOMPARE(textOf(p, 5, 3), QStringLiteral("Blessed are the poor in spirit: for theirs is the kingdom of heaven."));
        QVERIFY(warned(p, {"heading", "The Sermon on the Mount"}));
        QVERIFY(warned(p, {"heading", "The Beatitudes"}));
        QVERIFY(warned(p, {"Matthew 5:1-4"}));
        QVERIFY(warned(p, {"King James Version"}));
        QVERIFY(warned(p, {"(A)", "Matthew 5:1"}));
        QVERIFY(warned(p, {"(B)", "Matthew 5:3"}));
        QVERIFY(warned(p, {"Cross references"}));
        QVERIFY(p.passage.verses[2].paragraph);   // a heading starts a paragraph
    }

    // WEB leaves Acts 8:37 out; Bible Gateway shows its number and a footnote.
    void aVerseLeftOutIsMissing()
    {
        const PastedPassage p = parsePastedPassage(fixture("biblegateway-web-acts8.txt"), ref("Acts 8:35-38"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), (QStringList{"ACT 8:35", "ACT 8:36", "ACT 8:37", "ACT 8:38"}));
        QVERIFY(p.passage.verses[2].missing);
        QCOMPARE(p.passage.verses[2].text, QString());
        QVERIFY(!p.passage.verses[3].missing);
        QVERIFY(warned(p, {"Acts 8:37", "no text"}));
    }

    // A whole psalm: its title comes before verse 1 and is dropped; poetry lines are breaks.
    void poetryKeepsItsLineBreaksAndThePsalmTitleIsDropped()
    {
        const PastedPassage p = parsePastedPassage(fixture("biblegateway-web-psalm23.txt"), ref("Psalm 23"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(p.passage.verses.size(), 6);
        QCOMPARE(textOf(p, 23, 1), QStringLiteral("Yahweh is my shepherd; I shall lack nothing."));
        QCOMPARE(p.passage.verses[0].markup, QStringLiteral("Yahweh is my shepherd;<br>I shall lack nothing."));
        QCOMPARE(p.passage.verses[5].markup,
                 QStringLiteral("Surely goodness and loving kindness shall follow me all the days of my life,<br>"
                                "and I will dwell in Yahweh’s house forever."));
        QVERIFY(warned(p, {"A Psalm by David."}));
    }

    // eBible.org: a chapter label line, non-breaking spaces after numbers, footnote symbols.
    void eBibleChapterLabelAndFootnoteSymbols()
    {
        const PastedPassage p = parsePastedPassage(fixture("ebible-web-romans8.txt"), ref("Romans 8:1-4"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), (QStringList{"ROM 8:1", "ROM 8:2", "ROM 8:3", "ROM 8:4"}));
        QVERIFY(textOf(p, 8, 1).endsWith("but according to the Spirit."));
        QVERIFY(warned(p, {"†", "Romans 8:1"}));
        QVERIFY(warned(p, {"8:1 NU omits"}));
        QVERIFY(warned(p, {"Public Domain"}));
        QVERIFY(warned(p, {"chapter number", "8"}));
    }

    void youVersionPageNumbersTouchTheText()
    {
        const PastedPassage p = parsePastedPassage(fixture("youversion-page-kjv-john3.txt"), ref("John 3:16-18"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), (QStringList{"JHN 3:16", "JHN 3:17", "JHN 3:18"}));
        QCOMPARE(textOf(p, 3, 16), john316);
        QCOMPARE(textOf(p, 3, 17), john317);
        QVERIFY(p.warnings.isEmpty());
    }

    void youVersionShareHasBracketedNumbersAReferenceAndALink()
    {
        const PastedPassage p = parsePastedPassage(fixture("youversion-share-kjv-john3.txt"), ref("John 3:16-18"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), (QStringList{"JHN 3:16", "JHN 3:17", "JHN 3:18"}));
        QCOMPARE(textOf(p, 3, 16), john316);
        QVERIFY(warned(p, {"reference", "John 3:16-18 KJV"}));
        QVERIFY(warned(p, {"link", "https://bible.com/bible/1/jhn.3.16-18.KJV"}));
    }

    // One verse, quoted, with its reference after the closing quote.
    void youVersionOneVerseNeedsNoNumber()
    {
        const PastedPassage p = parsePastedPassage(fixture("youversion-verse-kjv-john3.txt"), ref("John 3:16"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), QStringList{"JHN 3:16"});
        QCOMPARE(textOf(p, 3, 16), john316);
        QVERIFY(warned(p, {"reference", "John 3:16 KJV"}));
        QVERIFY(warned(p, {"link"}));
    }

    void notesShapes_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QString>("reference");
        QTest::addColumn<int>("verses");
        QTest::addColumn<QString>("dropped");
        QTest::newRow("reference first") << "notes-reference-first-kjv-romans8.txt" << "Romans 8:28-30" << 3
                                         << "Romans 8:28-30 (KJV)";
        QTest::newRow("numbered, reference last") << "notes-numbered-kjv-romans8.txt" << "Romans 8:28-29" << 2
                                                  << "Romans 8:28-29 KJV";
        QTest::newRow("superscript digits") << "notes-superscript-kjv-romans8.txt" << "Romans 8:28-29" << 2 << "";
    }
    void notesShapes()
    {
        QFETCH(QString, file);
        QFETCH(QString, reference);
        QFETCH(int, verses);
        QFETCH(QString, dropped);
        const PastedPassage p = parsePastedPassage(fixture(file), ref(reference));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(p.passage.verses.size(), verses);
        QCOMPARE(textOf(p, 8, 28), romans828);
        if (dropped.isEmpty())
            QVERIFY2(p.warnings.isEmpty(), qPrintable(p.warnings.join('\n')));
        else
            QVERIFY(warned(p, {dropped}));
    }

    // A paste that starts two verses late names the verses it lacks; nothing is guessed.
    void versesTheReferenceNamesButThePasteLacksAreMismatches()
    {
        const PastedPassage p = parsePastedPassage(fixture("biblegateway-web-romans8.txt"), ref("Rom 8:24-30"));
        QVERIFY(!p.ok());
        QCOMPARE(p.passage.verses.size(), 5);
        QCOMPARE(p.mismatches, QStringList{"Romans 8:24–25 isn't in the pasted text."});
    }

    // Verses beyond the reference are left out and named.
    void versesOutsideTheReferenceAreLeftOutAndNamed()
    {
        const PastedPassage p = parsePastedPassage(fixture("biblegateway-web-romans8.txt"), ref("Rom 8:26-28"));
        QVERIFY(!p.ok());
        QCOMPARE(numbers(p), (QStringList{"ROM 8:26", "ROM 8:27", "ROM 8:28"}));
        QCOMPARE(p.mismatches,
                 QStringList{"The pasted text has Romans 8:29–30, which Romans 8:26–28 doesn't include; it was left out."});
    }

    void aPasteOfOtherVersesMatchesNothing()
    {
        const PastedPassage p = parsePastedPassage(fixture("biblegateway-web-romans8.txt"), ref("John 3:16-17"));
        QVERIFY(!p.ok());
        QVERIFY(p.passage.verses.isEmpty());
        QVERIFY(p.mismatches.contains("John 3:16–17 isn't in the pasted text."));
    }

    void severalVersesNeedVerseNumbers()
    {
        const PastedPassage p = parsePastedPassage(john316 + ' ' + john317, ref("John 3:16-17"));
        QVERIFY(!p.ok());
        QVERIFY(p.passage.verses.isEmpty());
        QCOMPARE(p.mismatches, QStringList{"The pasted text has no verse numbers to match against John 3:16–17."});
    }

    void emptyTextHasNoVerses()
    {
        const PastedPassage p = parsePastedPassage(QStringLiteral(" \n\n "), ref("John 3:16"));
        QVERIFY(!p.ok());
        QVERIFY(p.passage.verses.isEmpty());
        QCOMPARE(p.mismatches, QStringList{"The pasted text has no verses."});
    }

    void numbersWithNoTextAreNotAPassage()
    {
        const PastedPassage p = parsePastedPassage(QStringLiteral("16 17 18"), ref("John 3:16-18"));
        QVERIFY(!p.ok());
        QCOMPARE(p.mismatches, QStringList{"The pasted text has verse numbers but no verse text."});
    }

    void withoutAReferenceNothingCanBeMatched()
    {
        const PastedPassage p = parsePastedPassage(QStringLiteral("16 ") + john316, {});
        QVERIFY(!p.ok());
        QCOMPARE(p.mismatches, QStringList{"The reading has no reference to match the verses against."});
    }

    // A whole chapter has no known end, but a verse skipped inside it is still named.
    void aVerseSkippedInAWholeChapterIsAMismatch()
    {
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("1 The LORD is my shepherd; I shall not want.\n2 He maketh me to lie down in green pastures.\n"
                           "4 Yea, though I walk through the valley of the shadow of death."),
            ref("Psalm 23"));
        QVERIFY(!p.ok());
        QCOMPARE(p.passage.verses.size(), 3);
        QCOMPARE(p.mismatches, QStringList{"Psalm 23:3 isn't in the pasted text."});
    }

    // Whatever is pasted, the parser reports rather than fails.
    void junkIsReportedNotFatal_data()
    {
        QTest::addColumn<QString>("text");
        QTest::newRow("brackets and numbers") << QStringLiteral("[[[ ]]] 999 ((( [1 2] 0 -5 3: :4 [16]");
        QTest::newRow("control characters") << QString::fromUtf16(u"\u0001\u0002 16\u0000 ‮￿");
        QTest::newRow("only numbers") << QStringLiteral("16 17 18 19 20");
        QTest::newRow("a long line") << QStringLiteral("16 ") + QString(200000, QChar('x'));
    }
    void junkIsReportedNotFatal()
    {
        QFETCH(QString, text);
        const PastedPassage p = parsePastedPassage(text, ref("John 3:16-18"));
        QVERIFY(!p.ok());
        QVERIFY(!p.mismatches.isEmpty());
    }

    // The dialog parses as the operator types, so a huge paste is cut short. Cut in the notes
    // after the passage, that's a warning; aPasteCutInsideThePassageIsAMismatch has the rest.
    void aHugePasteIsReadOnlyInPart()
    {
        QString text = QStringLiteral("16 ") + john316 + QStringLiteral(" 17 ") + john317 + QStringLiteral("\n\nFootnotes");
        for (int i = 0; i < 10000; ++i)
            text += QStringLiteral("\n3:16 Or only, 2 x 3");
        const PastedPassage p = parsePastedPassage(text, ref("John 3:16-17"));
        QVERIFY(p.ok());
        QVERIFY(warned(p, {"Only the first", "characters were read"}));
    }

    // Numbers in the text that don't follow the reference stay text.
    void numbersInTheTextStayText()
    {
        const QString text = QStringLiteral(
            "1 And it came to pass, that he took 12 loaves and 2 fishes. 2 And they did all eat, about 5000 men "
            "and 3 baskets. 3 And he went up 4 And he sent them away.");
        const PastedPassage p = parsePastedPassage(text, ref("Mark 6:1-4"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(textOf(p, 6, 1), QStringLiteral("And it came to pass, that he took 12 loaves and 2 fishes."));
        QCOMPARE(textOf(p, 6, 2), QStringLiteral("And they did all eat, about 5000 men and 3 baskets."));
        QCOMPARE(textOf(p, 6, 3), QStringLiteral("And he went up"));
        QCOMPARE(textOf(p, 6, 4), QStringLiteral("And he sent them away."));
    }

    // "John 3:35-4:2": Bible Gateway's chapter number, or a plain 1, starts the next chapter.
    void aRangeCanCrossIntoTheNextChapter_data()
    {
        QTest::addColumn<QString>("marker");
        QTest::newRow("chapter number") << "4";
        QTest::newRow("verse one") << "1";
    }
    void aRangeCanCrossIntoTheNextChapter()
    {
        QFETCH(QString, marker);
        const QString text = QStringLiteral("35 The Father loveth the Son. 36 He that believeth on the Son hath "
                                            "everlasting life.\n\n%1 When therefore the Lord knew. 2 (Though Jesus "
                                            "himself baptized not, but his disciples,)")
                                 .arg(marker);
        const PastedPassage p = parsePastedPassage(text, ref("John 3:35-4:2"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), (QStringList{"JHN 3:35", "JHN 3:36", "JHN 4:1", "JHN 4:2"}));
        QCOMPARE(textOf(p, 4, 2), QStringLiteral("(Though Jesus himself baptized not, but his disciples,)"));
    }

    // "Ps 23:1; John 3:16": each range's first verse moves on to that range.
    void severalRangesAreMatchedInTurn()
    {
        const QString text = QStringLiteral("1 The LORD is my shepherd; I shall not want.\n16 ") + john316;
        const PastedPassage p = parsePastedPassage(text, ref("Ps 23:1; John 3:16"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), (QStringList{"PSA 23:1", "JHN 3:16"}));
        QCOMPARE(textOf(p, 3, 16), john316);
    }

    // #232 review 1: a poetry line ending in a cross-reference letter, "(C)" or "(AB)", is
    // scripture, not a copyright or credit line.
    void poetryLinesEndingInCrossReferencesAreKept()
    {
        const PastedPassage p = parsePastedPassage(fixture("biblegateway-crossrefs-kjv-psalm23.txt"), ref("Psalm 23:1-3"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(textOf(p, 23, 1), QStringLiteral("The Lord is my shepherd; I shall not want."));
        QCOMPARE(textOf(p, 23, 2),
                 QStringLiteral("He maketh me to lie down in green pastures: he leadeth me beside the still waters."));
        QVERIFY(warned(p, {"(AB)", "Psalm 23:1"}));
        QVERIFY(warned(p, {"(C)", "Psalm 23:2"}));
        QVERIFY(warned(p, {"credit", "King James Version (KJV)"}));
        QVERIFY(warned(p, {"credit", "Public Domain"}));
    }

    void copyrightLinesStillGo_data()
    {
        QTest::addColumn<QString>("line");
        QTest::newRow("symbol") << QStringLiteral("Scripture quotations © 2011 by a publisher.");
        QTest::newRow("(c) and a year") << QStringLiteral("Text (c) 1995 a publisher");
        QTest::newRow("word") << QStringLiteral("Copyright 1982 by a publisher. Used by permission.");
        QTest::newRow("rights") << QStringLiteral("All rights reserved.");
        // #232 review 3: names whose abbreviation looks like a cross-reference letter run.
        QTest::newRow("MSG") << QStringLiteral("The Message (MSG)");
        QTest::newRow("PHILLIPS") << QStringLiteral("J.B. Phillips New Testament (PHILLIPS)");
        QTest::newRow("JUB") << QStringLiteral("Jubilee Bible 2000 (JUB)");
        QTest::newRow("DRA") << QStringLiteral("Douay-Rheims 1899 American Edition (DRA)");
        QTest::newRow("(C) and a year first") << QStringLiteral("(C) 2011 Biblica, Inc.");
        // #232 review round 3: a comma in the name, and names starting with a number.
        QTest::newRow("AMPC") << QStringLiteral("Amplified Bible, Classic Edition (AMPC)");
        QTest::newRow("KJ21") << QStringLiteral("21st Century King James Version (KJ21)");
        QTest::newRow("GNV") << QStringLiteral("1599 Geneva Bible (GNV)");
    }
    void copyrightLinesStillGo()
    {
        QFETCH(QString, line);
        const PastedPassage p = parsePastedPassage(QStringLiteral("16 ") + john316 + '\n' + line, ref("John 3:16"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(textOf(p, 3, 16), john316);
        QVERIFY(warned(p, {"credit"}));
    }

    // #232 review 2: a whole chapter ends where the Bible says, not where the paste stops.
    void aWholeChapterCutShortIsAMismatch()
    {
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 23}, 6}};
        const QString verses1to4 = QStringLiteral(
            "1 The LORD is my shepherd; I shall not want.\n2 He maketh me to lie down in green pastures.\n"
            "3 He restoreth my soul.\n4 Yea, though I walk through the valley of the shadow of death.");
        const PastedPassage p = parsePastedPassage(verses1to4, ref("Psalm 23"), lengths);
        QVERIFY(!p.ok());
        QCOMPARE(p.mismatches, QStringList{"Psalm 23:5–6 isn't in the pasted text. If this translation ends Psalm 23 "
                                           "at verse 4, type the reference as Psalm 23:1–4."});
    }

    // #232 review 3, E: translations number some chapters' ends differently (3 John 1:15 in
    // modern translations, KJV 14), so a verse past the bundled Bible's count is kept, with a
    // warning, rather than block a correct paste.
    void aVersePastTheCountedEndIsKeptWithAWarning()
    {
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 117}, 1}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("1 O praise the LORD, all ye nations[a]: praise him, all ye people.\n2 For his merciful "
                           "kindness is great toward us: and the truth of the LORD endureth for ever. Praise ye the LORD."),
            ref("Psalm 117"), lengths);
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QVERIFY(warned(p, {"footnote"}));   // so there's another warning to come first
        QCOMPARE(numbers(p), (QStringList{"PSA 117:1", "PSA 117:2"}));
        QVERIFY2(warned(p, {"Psalm 117:2", "past the end"}), qPrintable(p.warnings.join('\n')));
        QVERIFY(p.warnings.first().contains("Psalm 117:2 is past the end of Psalm 117"));   // first, where it's seen
        QVERIFY(p.warnings.first().endsWith("has it."));
    }

    // Without a Bible to count them, the end can't be checked, and the operator is told.
    void aWholeChapterWithoutItsLengthIsAWarning()
    {
        const PastedPassage p = parsePastedPassage(QStringLiteral("1 The LORD is my shepherd; I shall not want."),
                                                   ref("Psalm 23"));
        QVERIFY(warned(p, {"Psalm 23", "end"}));
    }

    // "Romans 8" pasted from verse 8: the 8 is verse 8, since no 2 follows it.
    void theChapterNumberIsVerseOneOnlyBeforeATwo()
    {
        const ChapterLengths lengths{{{QStringLiteral("ROM"), 8}, 39}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("8 So then they that are in the flesh cannot please God. 9 But ye are not in the flesh, but in "
                           "the Spirit."),
            ref("Romans 8"), lengths);
        QVERIFY(!p.ok());
        QCOMPARE(numbers(p), (QStringList{"ROM 8:8", "ROM 8:9"}));
        QCOMPARE(p.mismatches, QStringList{"Romans 8:1–7, 10–39 isn't in the pasted text."});
    }

    // #232 review 3: an ordinal, or a number after a comma, doesn't move a verse boundary.
    void ordinalsAndNumbersAfterCommasStayText()
    {
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("1 And on the 2nd day he rose. 2 And he fed them, 3 loaves for all. 3 And they ate, "
                           "4 men at a table. 4 And they went."),
            ref("Mark 6:1-4"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(textOf(p, 6, 1), QStringLiteral("And on the 2nd day he rose."));
        QCOMPARE(textOf(p, 6, 2), QStringLiteral("And he fed them, 3 loaves for all."));
        QCOMPARE(textOf(p, 6, 3), QStringLiteral("And they ate, 4 men at a table."));
    }

    void aVerseNumberThatComesTwiceIsAMismatch()
    {
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("16 ") + john316 + QStringLiteral("\n17 ") + john317 + QStringLiteral("\n17 ") + john317,
            ref("John 3:16-17"));
        QVERIFY(!p.ok());
        QCOMPARE(p.mismatches, QStringList{"John 3:17 comes twice in the pasted text."});
    }

    // #232 review 4: long lines are never tried as references or credit lines, which could
    // take quadratic time.
    void aLongLineIsQuick()
    {
        QString line;
        while (line.size() < 99'000)
            line += QStringLiteral("Word ");
        const QString text = QStringLiteral("16 ") + john316 + '\n' + line;
        const ParseTimes times = timeParsing(text, [](const QString &t) { parsePastedPassage(t, ref("John 3:16")); });
        QVERIFY2(times.looksLinear(), qPrintable(times.describe()));
    }

    // #232 review 5: Bible Gateway puts a notes section under each passage of several; the
    // next passage's reference line ends it.
    void aNotesSectionEndsAtTheNextPassage()
    {
        const QString text = QStringLiteral(
            "Psalm 23:1\nKing James Version\n23 The LORD is my shepherd; I shall not want.(A)\n\nCross references\n\n"
            "Psalm 23:1 : Isaiah 40:11\n\nJohn 3:16\nKing James Version\n16 ") + john316
            + QStringLiteral("\n\nFootnotes\n\n3:16 Or only\n\nKing James Version (KJV)\nPublic Domain");
        const PastedPassage p = parsePastedPassage(text, ref("Ps 23:1; John 3:16"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), (QStringList{"PSA 23:1", "JHN 3:16"}));
        QCOMPARE(textOf(p, 3, 16), john316);
        QVERIFY(warned(p, {"3:16 Or only"}));
    }

    // #232 review 3, B: Bible Gateway's chapter number stands for verse 1 even when verse 2's
    // number is weak, after verse 1's closing comma (KJV Philippians 2:1-3).
    void theChapterNumberIsVerseOneBeforeAWeakTwo()
    {
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("2 If there be therefore any consolation in Christ, if any comfort of love, if any fellowship "
                           "of the Spirit, if any bowels and mercies, 2 Fulfil ye my joy, that ye be likeminded, having "
                           "the same love, being of one accord, of one mind. 3 Let nothing be done through strife or "
                           "vainglory; but in lowliness of mind let each esteem other better than themselves."),
            ref("Phil 2:1-3"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p).size(), 3);
        QVERIFY(textOf(p, 2, 1).startsWith(QStringLiteral("If there be")));
        QVERIFY(textOf(p, 2, 2).startsWith(QStringLiteral("Fulfil ye")));
    }

    // #232 review 3, C: a cross-reference entry for a book named with a digit is still a note.
    void crossReferencesForNumberedBooksStayNotes()
    {
        const QString text = QStringLiteral(
            "1 Corinthians 13:4-5\nKing James Version\n4 Charity suffereth long, and is kind;(A) charity envieth not; "
            "charity vaunteth not itself, is not puffed up,\n5 Doth not behave itself unseemly, seeketh not her own, is "
            "not easily provoked, thinketh no evil;(B)\n\nCross references\n\n1 Corinthians 13:4 : Proverbs 10:12\n"
            "1 Corinthians 13:5 : 1 Peter 4:8\n\nKing James Version (KJV)\nPublic Domain");
        const PastedPassage p = parsePastedPassage(text, ref("1 Cor 13:4-5"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p).size(), 2);
        QVERIFY(textOf(p, 13, 5).endsWith(QStringLiteral("thinketh no evil;")));
        QVERIFY(warned(p, {"Proverbs 10:12"}));
    }

    // #232 review 3, D: the reference line of a book named with a digit isn't taken as verse 1.
    void aReferenceLineForANumberedBookIsDropped()
    {
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("1 Corinthians 13:1-2\nKing James Version\n13 Though I speak with the tongues of men and of "
                           "angels, and have not charity, I am become as sounding brass, or a tinkling cymbal.\n2 And "
                           "though I have the gift of prophecy, and understand all mysteries, and all knowledge; and "
                           "though I have all faith, so that I could remove mountains, and have not charity, I am "
                           "nothing."),
            ref("1 Cor 13:1-2"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QVERIFY2(textOf(p, 13, 1).startsWith(QStringLiteral("Though I speak")), qPrintable(textOf(p, 13, 1)));
        QVERIFY(warned(p, {"reference", "1 Corinthians 13:1-2"}));
    }

    // #232 review round 3: a number one past the chapter in verse 1's text ("the 3 of them")
    // doesn't stop the chapter number standing for verse 1; only one right after it could.
    void aTextNumberInVerseOneDoesntMoveTheChapterNumber()
    {
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("2 And the 3 of them went up, and came to the city. 2 And it came to pass in the morning."),
            ref("Ruth 2:1-2"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QVERIFY(textOf(p, 2, 1).startsWith(QStringLiteral("And the 3 of them")));
    }

    // #232 review round 3: a range across chapters that ends early is hinted as the whole
    // range with its new end, not its last chapter alone.
    void theHintForARangeAcrossChaptersKeepsItsStart()
    {
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 117}, 2}, {{QStringLiteral("PSA"), 118}, 3}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("1 O praise the LORD, all ye nations.\n2 For his merciful kindness is great toward us.\n"
                           "118 O give thanks unto the LORD; for he is good.\n2 Let Israel now say."),
            ref("Psalm 117-118"), lengths);
        QCOMPARE(p.mismatches.size(), 1);
        QVERIFY2(p.mismatches[0].endsWith(QStringLiteral("type the reference as Psalms 117:1–118:2.")),
                 qPrintable(p.mismatches[0]));
    }

    // #232 review round 4: the early-end hint is for a range's last chapter only; earlier
    // chapters that end where the count says get none.
    void noHintForAnEarlierChapterOfARange()
    {
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 117}, 3}, {{QStringLiteral("PSA"), 118}, 2}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("1 O praise the LORD, all ye nations.\n2 For his merciful kindness is great toward us.\n"
                           "118 O give thanks unto the LORD; for he is good.\n2 Let Israel now say."),
            ref("Psalm 117-118"), lengths);
        QCOMPARE(p.mismatches.size(), 1);
        QVERIFY2(!p.mismatches[0].contains("type the reference"), qPrintable(p.mismatches[0]));
    }

    // #232 review round 4: a translation that numbers a chapter well past the count (NABRE's
    // Malachi 3:1-24, KJV 3:1-18 and 4:1-6) is told how to get it through: type the range.
    void aChapterNumberedFurtherSaysToTypeTheRange()
    {
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 117}, 2}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("1 O praise the LORD, all ye nations.\n2 For his merciful kindness is great toward us.\n"
                           "3 Praise ye the LORD.\n4 Praise him."),
            ref("Psalm 117"), lengths);
        QVERIFY(!p.ok());
        QVERIFY2(p.mismatches.join(' ').contains("If this translation numbers Psalm 117 to verse 4, type the reference "
                                                 "as Psalm 117:1–4."),
                 qPrintable(p.mismatches.join('\n')));
    }

    // #232 review round 5: a typed end is taken as written, so following the hint works even
    // with the chapter counted.
    void aTypedEndPastTheCountIsTakenAsWritten()
    {
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 117}, 2}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("1 O praise the LORD, all ye nations.\n2 For his merciful kindness is great toward us.\n"
                           "3 Praise ye the LORD.\n4 Praise him."),
            ref("Psalm 117:1-4"), lengths);
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p).size(), 4);
        QVERIFY(warned(p, {"Psalm 117:3–4 are past the end"}));   // one line for the run
    }

    // #340: a typed end past the counted end stops where the paste ends, as a bundled Bible
    // stops at its last verse.
    void aTypedEndPastTheCountStopsWhereThePasteEnds_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("verses");
        QTest::newRow("at the count") << QStringLiteral("1 O praise the LORD.\n2 For his kindness is great.")
                                      << QStringList{"PSA 117:1", "PSA 117:2"};
        QTest::newRow("past the count") << QStringLiteral("1 O praise the LORD.\n2 For his kindness is great.\n"
                                                          "3 Praise ye the LORD.")
                                        << QStringList{"PSA 117:1", "PSA 117:2", "PSA 117:3"};
    }

    void aTypedEndPastTheCountStopsWhereThePasteEnds()
    {
        QFETCH(QString, text);
        QFETCH(QStringList, verses);
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 117}, 2}};
        const PastedPassage p = parsePastedPassage(text, ref("Psalm 117:1-9"), lengths);
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p), verses);
    }

    // #340, thermo: the start is also past the count, so there is no count to check against, and
    // the range ends where the paste ends. NABRE numbers Malachi 3 to verse 24, and the KJV to 18.
    void aRangeStartingPastTheCountStopsWhereThePasteEnds()
    {
        const ChapterLengths lengths{{{QStringLiteral("MAL"), 3}, 18}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("19 For the day is coming.\n20 But for you the sun shall rise.\n21 You shall tread.\n"
                           "22 Remember the law.\n23 I am sending you Elijah.\n24 He will turn the hearts."),
            ref("Malachi 3:19-30"), lengths);
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(numbers(p).size(), 6);
        QCOMPARE(numbers(p).last(), QStringLiteral("MAL 3:24"));
    }

    // #340 review: past the count the paste is still checked up to its last verse, so a verse
    // lost in the copy is a mismatch, whether the start is before the count or past it.
    void aGapPastTheCountIsAMismatch_data()
    {
        QTest::addColumn<QString>("reference");
        QTest::newRow("start before the count") << QStringLiteral("Malachi 3:17-24");
        QTest::newRow("start past the count") << QStringLiteral("Malachi 3:19-24");
    }

    void aGapPastTheCountIsAMismatch()
    {
        QFETCH(QString, reference);
        const ChapterLengths lengths{{{QStringLiteral("MAL"), 3}, 18}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("17 They shall be mine.\n18 Then you shall see.\n19 For the day is coming.\n"
                           "20 But for you the sun shall rise.\n22 Remember the law.\n23 I am sending Elijah.\n"
                           "24 He will turn the hearts."),
            ref(reference), lengths);
        QCOMPARE(p.mismatches, QStringList{"Malachi 3:21 isn't in the pasted text."});
    }

    // #340: the count still checks a paste that stops before the count, as it does for a whole
    // chapter.
    void aTypedEndPastTheCountChecksThePasteReachesTheCount()
    {
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 23}, 6}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("2 He maketh me to lie down in green pastures.\n3 He restoreth my soul.\n"
                           "4 Yea, though I walk through the valley of the shadow of death."),
            ref("Psalm 23:2-9"), lengths);
        QCOMPARE(p.mismatches, QStringList{"Psalm 23:5–6 isn't in the pasted text. If this translation ends Psalm 23 "
                                           "at verse 4, type the reference as Psalm 23:2–4."});
    }

    // #232 review round 5: with two chapters numbered further, one corrected reference keeps
    // every range, in order.
    void oneHintKeepsEveryRange()
    {
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 117}, 1}, {{QStringLiteral("PSA"), 23}, 1}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("1 O praise the LORD.\n2 For his merciful kindness.\n3 Praise ye the LORD.\n"
                           "23 The LORD is my shepherd.\n2 He maketh me to lie down.\n3 He restoreth my soul."),
            ref("Psalm 117; Psalm 23"), lengths);
        QVERIFY(!p.ok());
        QVERIFY2(p.mismatches.join(' ').contains("type the reference as Psalm 117:1–3; 23:1–3."),
                 qPrintable(p.mismatches.join('\n')));
    }

    // #232 review round 6: a long numbered list past a counted chapter stays quick. (Verse
    // numbers stop at 999, so this bounds the parse rather than catching the old rescan.)
    void aLongNumberedListPastTheCountIsQuick()
    {
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 117}, 2}};
        QString text;
        for (int n = 0; text.size() < 99'000; ++n)   // verse numbers have at most 3 digits
            text += QString::number(n % 999 + 1) + QStringLiteral(" x\n");
        const ParseTimes times =
            timeParsing(text, [&](const QString &t) { parsePastedPassage(t, ref("Psalm 117"), lengths); });
        QVERIFY2(times.looksLinear(), qPrintable(times.describe()));
    }

    // #232 review round 3: one verse past the count is a translation's numbering; two or more
    // is something else (the next chapter, an outline item) and stays a mismatch.
    void onlyOneVersePastTheCountIsKept()
    {
        const ChapterLengths lengths{{{QStringLiteral("PSA"), 117}, 2}};
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("1 O praise the LORD, all ye nations.\n2 For his merciful kindness is great toward us.\n"
                           "4 Pray for the week ahead."),
            ref("Psalm 117"), lengths);
        QVERIFY(!p.ok());
        QVERIFY2(p.mismatches.join(' ').contains("117:4"), qPrintable(p.mismatches.join('\n')));
        QVERIFY2(!p.mismatches.join(' ').contains("type the reference"), "a gap before it: no hint");
        QVERIFY(p.warnings.isEmpty() || !p.warnings[0].contains("past the end"));
    }

    // From #232 review round 3. The first marker's look-ahead makes one pass, not one pass per
    // number. The per-number look-ahead was quadratic. In debug, it took 20 s and the parse takes
    // 0.3 s.
    void manyRepeatedNumbersAreQuick()
    {
        const ParseTimes times = timeParsing(QStringLiteral("5\n").repeated(49'500),
                                             [](const QString &t) { parsePastedPassage(t, ref("John 3:16")); });
        QVERIFY2(times.looksLinear(), qPrintable(times.describe()));
    }

    // #232 review 6: lines dropped between verses are kept with the verse they followed, so
    // the preview can show them in place.
    void linesDroppedBetweenVersesAreKeptInPlace()
    {
        const PastedPassage headings = parsePastedPassage(fixture("biblegateway-headings-kjv-matthew5.txt"),
                                                          ref("Matt 5:1-4"));
        QCOMPARE(headings.droppedInside, (QList<DroppedLine>{{1, QStringLiteral("The Beatitudes")}}));

        const PastedPassage selah = parsePastedPassage(
            QStringLiteral("2 Many there be which say of my soul,\nThere is no help for him in God.\nSelah\n"
                           "3 But thou, O LORD, art a shield for me."),
            ref("Psalm 3:2-3"));
        QCOMPARE(selah.droppedInside, (QList<DroppedLine>{{0, QStringLiteral("Selah")}}));
    }

    // #232 review 9: a superscript digit touching a word is a footnote mark, not text.
    void aSuperscriptTouchingAWordIsAFootnote()
    {
        const PastedPassage p = parsePastedPassage(
            QStringLiteral("¹⁶ For God so loved the world,¹ that he gave his only begotten Son"), ref("John 3:16"));
        QVERIFY2(p.ok(), qPrintable(p.mismatches.join('\n')));
        QCOMPARE(textOf(p, 3, 16), QStringLiteral("For God so loved the world, that he gave his only begotten Son"));
        QVERIFY(warned(p, {"footnote", "¹", "John 3:16"}));
    }

    // #232 review 10: a paste cut at the length limit inside the passage is incomplete.
    void aPasteCutInsideThePassageIsAMismatch()
    {
        QString text = QStringLiteral("16 ") + john316 + QStringLiteral(" 17");
        while (text.size() < 120'000)
            text += QStringLiteral(" and the world");
        const PastedPassage p = parsePastedPassage(text, ref("John 3:16-17"));
        QVERIFY(!p.ok());
        QVERIFY2(p.mismatches.join('\n').contains("cut"), qPrintable(p.mismatches.join('\n')));
    }
};

QTEST_GUILESS_MAIN(PassagePasteTest)
#include "tst_passagepaste.moc"
