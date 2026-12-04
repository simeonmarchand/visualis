#include "scripture/pastedpassage.h"

#include <QFile>
#include <QtTest>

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

    // The dialog parses as the operator types, so a huge paste is cut short, with a warning.
    void aHugePasteIsReadOnlyInPart()
    {
        QString text = QStringLiteral("16 ") + john316 + QStringLiteral(" 17 ") + john317;
        for (int i = 0; i < 40000; ++i)
            text += QStringLiteral(" and 2 x 3");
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
};

QTEST_GUILESS_MAIN(PassagePasteTest)
#include "tst_passagepaste.moc"
