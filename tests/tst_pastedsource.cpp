#include "scripture/expansion.h"
#include "scripture/itempassage.h"
#include "scripture/pastedsource.h"

#include <QtTest>

using namespace visualis;

// Pasted passages served as verses (Phase 4 spec, section 7, #207). KJV text (public domain)
// stands in for the pasted translation's.
namespace {

const QString kJohn316 = QStringLiteral(
    "16 For God so loved the world, that he gave his only begotten Son, that whosoever believeth in him should not "
    "perish, but have everlasting life.\n");
const QString kJohn317 = QStringLiteral(
    "17 For God sent not his Son into the world to condemn the world; but that the world through him might be "
    "saved.\n");
const QString kJohn318 = QStringLiteral(
    "18 He that believeth on him is not condemned: but he that believeth not is condemned already.\n");

// A bundled Bible with one translation, the KJV. It holds the two verses of Psalm 1 and
// John 3:16-20.
class TinyBible final : public VerseSource
{
public:
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override
    {
        if (translation != QLatin1String("KJV"))
            return {{}, QStringLiteral("%1 isn't in the bundled Bibles.").arg(translation)};
        static const QList<Verse> all = {
            {"PSA", 1, 1, 1, false, "Blessed is the man.", "Blessed is the man.", false},
            {"PSA", 1, 2, 2, false, "But his delight is in the law.", "But his delight is in the law.", false},
            {"JHN", 3, 16, 16, false, "Bundled sixteen.", "Bundled sixteen.", false},
            {"JHN", 3, 17, 17, false, "Bundled seventeen.", "Bundled seventeen.", false},
            {"JHN", 3, 18, 18, false, "Bundled eighteen.", "Bundled eighteen.", false},
            {"JHN", 3, 19, 19, false, "Bundled nineteen.", "Bundled nineteen.", false},
            {"JHN", 3, 20, 20, false, "Bundled twenty.", "Bundled twenty.", false},
        };
        Passage p{translation, ranges, {}};
        for (const VerseRange &r : ranges)
            for (const Verse &v : all)
                if (v.book == r.book && v.chapter >= r.startChapter && v.chapter <= r.endChapter
                    && v.verse >= r.startVerse.value_or(0) && v.verse <= r.endVerse.value_or(1000))
                    p.verses << v;
        if (p.verses.isEmpty())
            return {p, QStringLiteral("%1 has none of %2.").arg(translation, formatReference(ranges))};
        return {p, {}};
    }
};

// A reading of `reference` with `text` pasted for `abbrev`.
ServiceItem reading(const QString &reference, const QString &abbrev, const QString &text)
{
    ServiceItem item;
    item.kind = ServiceItem::Kind::Scripture;
    item.body = reference;
    if (!itempassage::setPastedText(item.passage, abbrev, text, reference).isEmpty())
        qFatal("over the caps");
    return item;
}

QList<VerseRange> ref(const QString &reference)
{
    return parseReference(reference).ranges;
}

QList<int> numbers(const PassageResult &r)
{
    QList<int> out;
    for (const Verse &v : r.passage.verses)
        out << v.verse;
    return out;
}

} // namespace

class PastedSourceTest : public QObject
{
    Q_OBJECT

private slots:
    void aPastedTranslationComesFromItsText()
    {
        TinyBible bible;
        const ServiceItem item = reading("John 3:16-17", "NLT", kJohn316 + kJohn317);
        PastedSource source(bible, item, "KJV");
        const PassageResult r = source.verses("nlt", ref("John 3:16-17"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.passage.translation, QStringLiteral("nlt"));
        QCOMPARE(numbers(r), (QList<int>{16, 17}));
        QCOMPARE(r.passage.verses[0].book, QStringLiteral("JHN"));
        QVERIFY(r.passage.verses[1].text.endsWith("might be saved."));
    }

    // #210: verse numbers alone can't tell John 3:16 from John 4:16, so text pasted for other
    // verses never shows, however well it would read.
    void staleTextIsNeverShown()
    {
        TinyBible bible;
        ServiceItem item = reading("John 3:16", "NLT", kJohn316);
        item.body = "John 4:16";   // however it changed: typed, re-imported, a week as a plain item
        PastedSource source(bible, item, "KJV");
        const PassageResult r = source.verses("NLT", ref("John 4:16"));
        QVERIFY(!r.ok());
        QVERIFY(r.passage.verses.isEmpty());
        QCOMPARE(r.error, QStringLiteral("The pasted NLT text is for John 3:16, not John 4:16. Paste it again for this reading."));
    }

    void otherTranslationsComeFromTheBundledBibles()
    {
        TinyBible bible;
        const ServiceItem item = reading("John 3:16", "NLT", kJohn316);
        PastedSource source(bible, item, "KJV");
        const PassageResult r = source.verses("KJV", ref("John 3:16"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.passage.verses.value(0).text, QStringLiteral("Bundled sixteen."));
        // A translation with nothing pasted gets the bundled Bibles' answer, error and all.
        QCOMPARE(source.verses("ESV", ref("John 3:16")).error, QStringLiteral("ESV isn't in the bundled Bibles."));
    }

    // Never guessed at: the expansion falls back, and the warning says why.
    void aPasteThatDoesntMatchTheReferenceIsAnError()
    {
        TinyBible bible;
        const ServiceItem item = reading("John 3:16-18", "NLT", kJohn316 + kJohn317);
        PastedSource source(bible, item, "KJV");
        const PassageResult r = source.verses("NLT", ref("John 3:16-18"));
        QCOMPARE(r.error, QStringLiteral("The pasted NLT text doesn't match John 3:16–18: John 3:18 isn't in the "
                                         "pasted text."));
        QVERIFY(r.passage.verses.isEmpty());
    }

    void aPasteWithNoVersesIsAnError()
    {
        TinyBible bible;
        const ServiceItem item = reading("John 3:16-17", "NLT", "Read full chapter");
        PastedSource source(bible, item, "KJV");
        QVERIFY(!source.verses("NLT", ref("John 3:16-17")).ok());
    }

    // As in the dialog, a whole chapter runs to its end in the bundled Bibles' count.
    void aWholeChapterIsCountedInTheBundledBibles()
    {
        TinyBible bible;
        const ServiceItem cutShort = reading("Psalm 1", "NLT", "1 Blessed is the man.");
        PastedSource early(bible, cutShort, "KJV");
        QVERIFY2(early.verses("NLT", ref("Psalm 1")).error.contains("Psalm 1:2 isn't in the pasted text"),
                 qPrintable(early.verses("NLT", ref("Psalm 1")).error));

        const ServiceItem wholeChapter = reading("Psalm 1", "NLT", "1 Blessed is the man.\n2 But his delight is in the law.");
        PastedSource whole(bible, wholeChapter, "KJV");
        QCOMPARE(numbers(whole.verses("NLT", ref("Psalm 1"))), (QList<int>{1, 2}));
    }

    // #340: a typed end past the count stops where the paste ends, as a bundled Bible stops at
    // its last verse.
    void aTypedEndPastTheCountStopsWhereThePasteEnds()
    {
        TinyBible bible;
        const ServiceItem item = reading("Psalm 1:1-9", "NLT", "1 Blessed is the man.\n2 But his delight is in the law.");
        PastedSource source(bible, item, "KJV");
        const PassageResult r = source.verses("NLT", ref("Psalm 1:1-9"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(numbers(r), (QList<int>{1, 2}));
    }

    // Expansion looks each range up on its own; the paste is read against the whole reference.
    void eachRangeOfTheReferenceIsServedFromOnePaste()
    {
        TinyBible bible;
        const ServiceItem item = reading("John 3:16, 18", "NLT", kJohn316 + kJohn318);
        PastedSource source(bible, item, "KJV");
        const QList<VerseRange> ranges = ref("John 3:16, 18");
        QCOMPARE(ranges.size(), 2);
        QCOMPARE(numbers(source.verses("NLT", {ranges[0]})), QList<int>{16});
        QCOMPARE(numbers(source.verses("NLT", {ranges[1]})), QList<int>{18});
        QCOMPARE(numbers(source.verses("NLT", ranges)), (QList<int>{16, 18}));
        // A verse the paste doesn't cover, as pairing's probes ask for, isn't there.
        QVERIFY(!source.verses("NLT", ref("John 3:17")).ok());
    }

    // Overlapping ranges show as written (#307). The second range shows the shared verses again,
    // as the bundled Bibles do. A paste may have each verse once, or the shared verses twice, as
    // Bible Gateway shows "John 3:16-18; 3:17-20". Each range is in Bible order, even when it
    // includes verses that appeared earlier in the paste.
    void overlappingRangesRepeatAsWritten_data()
    {
        QTest::addColumn<QString>("reference");
        QTest::addColumn<QString>("pasted");
        QTest::addColumn<QList<int>>("asWritten");
        // A verse pasted again has other text, so the first copy is seen to win.
        const auto verses = [](const QList<int> &numbers) {
            QString text;
            QList<int> pasted;
            for (int n : numbers) {
                const char *format = pasted.contains(n) ? "%1 Again %1.\n" : "%1 Pasted %1.\n";
                text += QString::fromLatin1(format).arg(n);
                pasted << n;
            }
            return text;
        };
        const QString forwards = QStringLiteral("John 3:16-18; 3:17-20");
        const QList<int> forwardsAsWritten{16, 17, 18, 17, 18, 19, 20};
        QTest::newRow("each verse once") << forwards << verses({16, 17, 18, 19, 20}) << forwardsAsWritten;
        QTest::newRow("as written") << forwards << verses(forwardsAsWritten) << forwardsAsWritten;
        const QList<int> backwardsAsWritten{17, 18, 19, 20, 16, 17, 18};
        QTest::newRow("a later range goes back, as written")
            << QStringLiteral("John 3:17-20; 3:16-18") << verses(backwardsAsWritten) << backwardsAsWritten;
    }

    void overlappingRangesRepeatAsWritten()
    {
        QFETCH(QString, reference);
        QFETCH(QString, pasted);
        QFETCH(QList<int>, asWritten);
        TinyBible bible;
        const ServiceItem item = reading(reference, "NLT", pasted);
        PastedSource source(bible, item, "KJV");

        const PassageResult all = source.verses("NLT", ref(reference));
        QVERIFY2(all.ok(), qPrintable(all.error));
        QCOMPARE(numbers(all), asWritten);
        for (const Verse &v : all.passage.verses)
            QCOMPARE(v.text, QStringLiteral("Pasted %1.").arg(v.verse));

        const ScriptureExpansion e = expandScripture(item, source, {{"NLT", "NLT"}}, {}, RegionStyle{},
                                                     BudgetTextMeasure(40, 4, 0.1));
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
        QList<int> listed;
        for (const ReadingVerse &v : e.verses) {
            listed << v.number.toInt();
            QCOMPARE(v.text, QStringLiteral("Pasted %1.").arg(v.number));
        }
        QCOMPARE(listed, asWritten);
    }

    // #331: since #297, "John 3:16-18; 3:17-20" and "John 3:16-20" name the same verses, so text
    // pasted for one stays when the reference changes to the other. The text is read against the
    // reference it was pasted for, so Bible Gateway's repeats of 17 and 18 still match.
    void aPasteStaysWithAReferenceForTheSameVerses()
    {
        const QString pasted = QStringLiteral("16 Pasted 16.\n17 Pasted 17.\n18 Pasted 18.\n17 Again 17.\n"
                                              "18 Again 18.\n19 Pasted 19.\n20 Pasted 20.\n");
        TinyBible bible;
        ServiceItem item = reading("John 3:16-18; 3:17-20", "NLT", pasted);
        item.body = "John 3:16-20";
        PastedSource source(bible, item, "KJV");

        const PassageResult r = source.verses("NLT", ref("John 3:16-20"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(numbers(r), (QList<int>{16, 17, 18, 19, 20}));
        for (const Verse &v : r.passage.verses)
            QCOMPARE(v.text, QStringLiteral("Pasted %1.").arg(v.verse));

        const ScriptureExpansion e = expandScripture(item, source, {{"NLT", "NLT"}}, {}, RegionStyle{},
                                                     BudgetTextMeasure(40, 4, 0.1));
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
        QCOMPARE(e.verses.size(), 5);
    }

    // Text stored before #210 doesn't record what it was pasted for, so it's read against the
    // reading's reference.
    void textFromBeforeItsReferenceWasRecordedIsReadAgainstTheReadings()
    {
        TinyBible bible;
        ServiceItem item;
        item.kind = ServiceItem::Kind::Scripture;
        item.body = "John 3:16-17";
        item.passage["pasted"] = QJsonObject{{"NLT", QJsonObject{{"text", kJohn316 + kJohn317}}}};
        QVERIFY(itempassage::pastedFor(item.passage, "NLT").isEmpty());
        PastedSource source(bible, item, "KJV");
        const PassageResult r = source.verses("NLT", ref("John 3:16-17"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(numbers(r), (QList<int>{16, 17}));
        QVERIFY(r.passage.verses[1].text.endsWith("might be saved."));
    }

    // In the reverse case, text pasted for "John 3:16-20" supplies the overlapping ranges as
    // written.
    void aPasteForOneRangeServesOverlappingRangesForTheSameVerses()
    {
        TinyBible bible;
        ServiceItem item = reading("John 3:16-20", "NLT", "16 Pasted 16.\n17 Pasted 17.\n18 Pasted 18.\n"
                                                          "19 Pasted 19.\n20 Pasted 20.\n");
        item.body = "John 3:16-18; 3:17-20";
        PastedSource source(bible, item, "KJV");
        const PassageResult r = source.verses("NLT", ref("John 3:16-18; 3:17-20"));
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(numbers(r), (QList<int>{16, 17, 18, 17, 18, 19, 20}));
    }

    // A mismatch names the reference the text was checked against, and says where it came from
    // when the reading shows its verses written another way.
    void aMismatchNamesTheReferenceTheTextWasPastedFor()
    {
        TinyBible bible;
        ServiceItem item = reading("John 3:16-18; 3:17-20", "NLT",
                                   "16 Pasted 16.\n17 Pasted 17.\n18 Pasted 18.\n17 Again 17.\n18 Again 18.\n"
                                   "19 Pasted 19.\n");
        item.body = "John 3:16-20";
        PastedSource source(bible, item, "KJV");
        QCOMPARE(source.verses("NLT", ref("John 3:16-20")).error,
                 QStringLiteral("The pasted NLT text doesn't match John 3:16–18, 17–20 (the reference it was "
                                "pasted for): John 3:20 isn't in the pasted text."));
    }

    // Each translation's text is read against its own reference, even when a translation pasted for
    // another reference is looked up first (ESV here; a cache shared with NLT would bring #331 back).
    void eachTranslationIsReadAgainstTheReferenceItWasPastedFor()
    {
        TinyBible bible;
        ServiceItem item = reading("John 3:16-18; 3:17-20", "NLT",
                                   "16 Pasted 16.\n17 Pasted 17.\n18 Pasted 18.\n17 Again 17.\n18 Again 18.\n"
                                   "19 Pasted 19.\n20 Pasted 20.\n");
        QVERIFY(itempassage::setPastedText(item.passage, "ESV",
                                           "16 Pasted 16.\n17 Pasted 17.\n18 Pasted 18.\n19 Pasted 19.\n"
                                           "20 Pasted 20.\n",
                                           "John 3:16-20")
                    .isEmpty());
        item.body = "John 3:16-20";
        PastedSource source(bible, item, "KJV");
        for (const QString translation : {"ESV", "NLT"}) {
            const PassageResult r = source.verses(translation, ref("John 3:16-20"));
            QVERIFY2(r.ok(), qPrintable(translation + ": " + r.error));
            QCOMPARE(numbers(r), (QList<int>{16, 17, 18, 19, 20}));
        }
    }
};

QTEST_MAIN(PastedSourceTest)
#include "tst_pastedsource.moc"
