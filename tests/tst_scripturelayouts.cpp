#include "live/liveitem.h"
#include "scripture/expansion.h"
#include "scripture/pairing.h"
#include "song/songlimits.h"

#include <QtTest>

#include <limits>

using namespace visualis;

// More than one translation in a reading: pairing, side by side and alternating (#209).

namespace {

// Synthetic verses in John 3; the text is whatever a test needs to measure.
Verse V(int number, const QString &text)
{
    return Verse{QStringLiteral("JHN"), 3, number, number, false, text, text, false};
}

Verse missingVerse(int number)
{
    Verse verse = V(number, QString());
    verse.missing = true;
    return verse;
}

// John 3:16-18, cut short (KJV, public domain).
QList<Verse> john3()
{
    return {Verse{"JHN", 3, 16, 16, false, "For God so loved", "For God so loved", false},
            Verse{"JHN", 3, 17, 17, false, "For God sent", "For God sent", false},
            Verse{"JHN", 3, 18, 18, true, "He that believeth on him is not Lord",
                  "He that believeth on him is not <sc>Lord</sc>", false}};
}

ServiceItem item(const QString &reference)
{
    ServiceItem i;
    i.id = QUuid::fromString(QStringLiteral("8d2b9c0e-6a1f-4e3b-9c7d-2f5e8a1b3c4d"));
    i.kind = ServiceItem::Kind::Scripture;
    i.title = reference;
    i.body = reference;
    return i;
}

// One line of twenty characters at size 0.1, and two.
const BudgetTextMeasure oneLine(20, 1, 0.1);
const BudgetTextMeasure twoLines(20, 2, 0.1);

// No shrinking: a slide holds what fits at maxSize.
RegionStyle noShrinkStyle()
{
    RegionStyle s;
    s.maxSize = 0.1;
    s.minSize = 0.1;
    return s;
}

// A source that returns only the verses each range names. Like the bundled Bibles, it refuses
// a missing chapter or a start verse past the end of its chapter, and it stops an end verse at
// the chapter's last verse (#209, #340).
struct RangedSource : VerseSource {
    QHash<QString, QList<Verse>> bibles;   // by translation
    PassageResult verses(const QString &translation, const QList<VerseRange> &ranges) override
    {
        if (!bibles.contains(translation))
            return {{}, QStringLiteral("no such translation: %1").arg(translation)};
        const QList<Verse> &all = bibles[translation];
        PassageResult out{Passage{translation, ranges, {}}, {}};
        for (const VerseRange &r : ranges) {
            const auto lastVerseIn = [&](int chapter) {
                int last = 0;
                for (const Verse &x : all)
                    if (x.book == r.book && x.chapter == chapter)
                        last = qMax(last, x.verseEnd);
                return last;
            };
            const int startLast = lastVerseIn(r.startChapter);
            const auto notThere = [&](int chapter, int last) {
                return PassageResult{{}, QStringLiteral("%1 %2 has %3 verses in %4")
                                             .arg(r.book).arg(chapter).arg(last).arg(translation)};
            };
            if (startLast == 0 || (r.startVerse && (*r.startVerse < 1 || *r.startVerse > startLast)))
                return notThere(r.startChapter, startLast);
            if (const int endLast = lastVerseIn(r.endChapter); endLast == 0 || (r.endVerse && *r.endVerse < 1))
                return notThere(r.endChapter, endLast);
            for (const Verse &x : all) {
                // A psalm title comes with verse 1 of its chapter, as in the bundled Bibles.
                const bool fromStart = x.chapter > r.startChapter
                    || (x.chapter == r.startChapter
                        && (x.verseEnd >= r.startVerse.value_or(0) || r.startVerse.value_or(1) == 1));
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

} // namespace

class PassageLayoutsTest : public QObject
{
    Q_OBJECT

private slots:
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
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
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
        const ScriptureExpansion e = expandScripture(item(reference), source, shown, PassageLayout::SideBySide,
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
                                               PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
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
        e = expandScripture(item("John 3:1-2"), source, {only("KJV"), only("WEB")}, PassageLayout::SideBySide,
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
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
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
            return expandScripture(item("John 3:1-5"), source, {only("KJV"), only("WEB")}, PassageLayout::Alternating,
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
                                                     PassageLayout::SideBySide, ScriptureOptions{}, noShrinkStyle(),
                                                     twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("main_2"), qPrintable(e.warnings[0]));
        QCOMPARE(e.song->groups.size(), 4);   // two slides in each
        QVERIFY(e.song->groups[1].label.endsWith("(WEB)"));
        QCOMPARE(e.song->defaultTemplate, builtInScriptureTemplateId());
    }

    // A template with main_2 but no attribution_2 ends the second column with its
    // attribution, as one with no attribution region ends main, so it can't silently
    // disappear. The splitter leaves room for it.
    void aSecondAttributionWithNoRegionEndsItsColumn()
    {
        RangedSource source;
        source.bibles["KJV"] = {V(16, "A sixteen"), V(17, "A seventeen")};
        source.bibles["WEB"] = {V(16, "B sixteen"), V(17, "B seventeen")};
        Template t = builtInSideBySideScriptureTemplate();
        t.id = QUuid::createUuid();
        t.regions.removeIf([](const TextRegion &r) { return r.id == QLatin1String("attribution_2"); });
        const BudgetTextMeasure wide(32, 1, 0.1);   // "16 A sixteen 17 A seventeen" and no more
        const auto expand = [&](const Template &tmpl) {
            return expandScripture(item("John 3:16-17"), source, {only("KJV"), {{"WEB", "W & B"}}},
                                   PassageLayout::SideBySide, scriptureOptions(tmpl), noShrinkStyle(), wide);
        };
        QCOMPARE(expand(builtInSideBySideScriptureTemplate()).song->groups.size(), 1);
        ScriptureExpansion e = expand(t);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups.size(), 2);   // room for "W & B" after the second column

        ServiceItem reading = item("John 3:16-17");
        e.song->defaultTemplate = t.id;
        const LiveItem live = liveItem(reading, e.song, templateSet({t}), {});
        QCOMPARE(live.slides.size(), 2);
        const Content content = live.slides[1].content.value_or(Content{});
        QCOMPARE(content.regions.value("main_2").text, numbered({{17, "B seventeen"}}) + "<br>W &amp; B");
        QCOMPARE(content.regions.value("attribution").text, QStringLiteral("KJV"));
        QVERIFY2(live.warnings.join(' ').contains("attribution_2"), qPrintable(live.warnings.join('\n')));
    }

    // Alternating: a verse cut across slides shows in the other translation after its last
    // part, not between its parts.
    void alternatingShowsACutVerseAfterItsLastPart()
    {
        RangedSource source;
        source.bibles["KJV"] = {V(16, "Aaaa bbbb. Cccc dddd."), V(17, "Ee")};
        source.bibles["WEB"] = {V(16, "Ffff"), V(17, "Gg")};
        const BudgetTextMeasure narrow(16, 1, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:16-17"), source, {only("KJV"), only("WEB")},
                                                     PassageLayout::Alternating, ScriptureOptions{}, noShrinkStyle(),
                                                     narrow);
        QVERIFY(e.song);
        QStringList shown;
        for (const Group &g : e.song->groups)
            shown << g.slides[0];
        QCOMPARE(shown, (QStringList{"16 Aaaa bbbb.", "Cccc dddd. 17 Ee", "16 Ffff 17 Gg"}));
    }

    // Each translation shown falls back on its own; one already shown isn't shown twice.
    void eachTranslationFallsBackOnItsOwn()
    {
        RangedSource source;
        source.bibles["BSB"] = john3();
        source.bibles["WEB"] = john3();
        ScriptureExpansion e = expandScripture(item("John 3:16-18"), source,
                                               {{{"ESV", "ESV"}, {"BSB", "BSB"}}, {{"WEB", "WEB"}, {"BSB", "BSB"}}},
                                               PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(), twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups[0].regionText["attribution"], QStringLiteral("BSB"));
        QCOMPARE(e.song->groups[0].regionText["attribution_2"], QStringLiteral("WEB"));
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("ESV") && e.warnings[0].contains("BSB"), qPrintable(e.warnings[0]));

        e = expandScripture(item("John 3:16-18"), source, {{{"BSB", "BSB"}}, {{"ESV", "ESV"}, {"BSB", "BSB"}}},
                            PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(), twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("ESV"), qPrintable(e.warnings[0]));
        QVERIFY(!e.song->groups[0].regionText.contains("main_2"));

        // None of them: no song, and why.
        e = expandScripture(item("John 3:16-18"), source, {only("ESV"), only("NIV")}, PassageLayout::SideBySide,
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
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     huge);
        QVERIFY(e.song);
        QCOMPARE(e.warnings.size(), 1);
        QCOMPARE(e.song->groups.last().label, QStringLiteral("Psalm 119:1–%1").arg(kMaxScriptureVerses));
    }

    // Review round 1: alternating shows each verse once per translation, so its cap is shared
    // among them, and the song stays within the group limit.
    void aVeryLongAlternatingPassageStaysWithinTheGroupLimit()
    {
        RangedSource source;
        for (int v = 1; v <= kMaxScriptureVerses; ++v) {
            source.bibles["KJV"] << Verse{"PSA", 119, v, v, false, "xxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxx", false};
            source.bibles["WEB"] << Verse{"PSA", 119, v, v, false, "yyyyyyyyyyyyyyy", "yyyyyyyyyyyyyyy", false};
        }
        const ScriptureExpansion e = expandScripture(item("Psalm 119"), source, {only("KJV"), only("WEB")},
                                                     PassageLayout::Alternating, ScriptureOptions{}, noShrinkStyle(),
                                                     oneLine);   // a verse to a slide
        QVERIFY(e.song);
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains(QString::number(kMaxScriptureVerses / 2)), qPrintable(e.warnings[0]));
        QCOMPARE(e.song->groups.size(), kMaxScriptureVerses);
        QVERIFY2(songLimitError(*e.song).isEmpty(), qPrintable(songLimitError(*e.song)));
    }

    // Review round 1: KJV ends Revelation 12 at verse 17 where BSB has an 18th. A range past a
    // translation's last verse leaves that verse a gap rather than drop the translation.
    void aVersePastOneTranslationsChapterEndIsAGap()
    {
        RangedSource source;
        source.bibles["KJV"] = {Verse{"REV", 12, 16, 16, false, "K16", "K16", false},
                                Verse{"REV", 12, 17, 17, false, "K17", "K17", false}};
        source.bibles["BSB"] = {Verse{"REV", 12, 16, 16, false, "B16", "B16", false},
                                Verse{"REV", 12, 17, 17, false, "B17", "B17", false},
                                Verse{"REV", 12, 18, 18, false, "B18", "B18", false}};
        const BudgetTextMeasure wide(80, 4, 0.1);
        // As the app asks: each translation, then the church's fallback.
        const ScriptureExpansion e = expandScripture(item("Revelation 12:16-18"), source,
                                                     {{{"KJV", "KJV"}, {"BSB", "BSB"}}, only("BSB")},
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     wide);
        QVERIFY(e.song);
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
        QCOMPARE(e.song->groups[0].regionText["main"], numbered({{16, "K16"}, {17, "K17"}, {18, ""}}));
        QCOMPARE(e.song->groups[0].regionText["main_2"], numbered({{16, "B16"}, {17, "B17"}, {18, "B18"}}));
    }

    // #340: an end past a chapter's end stops at each translation's last verse with no note, so
    // the columns may end on different verses.
    void aRangePastTheEndStopsAtEachTranslationsLastVerse_data()
    {
        QTest::addColumn<int>("layout");
        QTest::newRow("single") << int(PassageLayout::Single);
        QTest::newRow("side by side") << int(PassageLayout::SideBySide);
        QTest::newRow("alternating") << int(PassageLayout::Alternating);
    }

    void aRangePastTheEndStopsAtEachTranslationsLastVerse()
    {
        QFETCH(int, layout);
        RangedSource source;
        source.bibles["KJV"] = QList<Verse>{V(16, "K16"), V(17, "K17")};
        source.bibles["BSB"] = QList<Verse>{V(16, "B16"), V(17, "B17"), V(18, "B18")};
        const QList<QList<ScriptureTranslation>> shown = PassageLayout(layout) == PassageLayout::Single
            ? QList<QList<ScriptureTranslation>>{only("KJV")}
            : QList<QList<ScriptureTranslation>>{only("KJV"), only("BSB")};
        const BudgetTextMeasure wide(200, 4, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:16-99"), source, shown, PassageLayout(layout),
                                                     sideBySideOptions(), noShrinkStyle(), wide);
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
        QHash<QString, QStringList> onSlides;
        static const QRegularExpression verseText(QStringLiteral("\\b([KB])(\\d+)\\b"));
        for (const Group &g : e.song->groups)
            for (const QString &slide : g.slides)
                for (const QRegularExpressionMatch &m : verseText.globalMatch(slide))
                    onSlides[m.captured(1)] << m.captured(2);
        QCOMPARE(onSlides.value("K"), (QStringList{"16", "17"}));
        if (PassageLayout(layout) != PassageLayout::Single)
            QCOMPARE(onSlides.value("B"), (QStringList{"16", "17", "18"}));
    }

    // #340 review: past the end through the moved-verse path (WEB has the doxology at
    // 14:24-26), both columns stop at 14:23 with no note.
    void aRangePastTheEndOfMovedVersesStopsAtTheLastVerse()
    {
        RangedSource source;
        source.bibles["KJV"] = romansStandard();
        source.bibles["WEB"] = romansMoved();
        const BudgetTextMeasure wide(200, 4, 0.1);
        const ScriptureExpansion e = expandScripture(item("Romans 14:22-26"), source, {only("KJV"), only("WEB")},
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     wide);
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
        QStringList shown;
        for (const Group &g : e.song->groups)
            shown << g.slides.join(' ');
        const QString all = shown.join(' ');
        QVERIFY2(all.contains("Std 14.23") && all.contains("Web 14.23"), qPrintable(all));
        QVERIFY2(!all.contains("doxology"), qPrintable(all));
    }

    // #340 review: verse 0 is an error side by side, as in the single layout, not retried from
    // the chapter's start.
    void aVerseZeroIsNotRetried()
    {
        RangedSource source;
        for (int psalm : {3, 4})
            for (int v = 1; v <= 3; ++v)
                source.bibles["KJV"] << Verse{"PSA", psalm, v, v, false, "x", "x", false};
        QVERIFY(!pairableVerses(source, "KJV", VerseRange{"PSA", 3, 0, 4, 2}).ok());
        QVERIFY(!pairableVerses(source, "KJV", VerseRange{"PSA", 3, 1, 4, 0}).ok());
    }

    // Round 3: a range into the next chapter may start past the end of its first chapter in every
    // translation shown. Single reports this as a lookup error, and this layout must too.
    void aRangeStartingPastTheEndInEveryTranslationIsReported()
    {
        const QString reference = QStringLiteral("John 3:40-4:3");
        RangedSource source;
        const QList<Verse> john4{Verse{"JHN", 4, 1, 1, false, "4:1", "4:1", false},
                                 Verse{"JHN", 4, 2, 2, false, "4:2", "4:2", false},
                                 Verse{"JHN", 4, 3, 3, false, "4:3", "4:3", false}};
        source.bibles["KJV"] = romansStandard() + QList<Verse>{V(16, "A16"), V(17, "A17"), V(18, "A18")} + john4;
        source.bibles["WEB"] = romansMoved() + QList<Verse>{V(16, "B16"), V(17, "B17"), V(18, "B18")} + john4;
        const BudgetTextMeasure wide(200, 4, 0.1);
        const ScriptureExpansion e = expandScripture(item(reference), source, {only("KJV"), only("WEB")},
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     wide);
        QVERIFY(e.song);
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("starts past the end of John 3"), qPrintable(e.warnings[0]));
    }

    // Round 3: a start verse that one translation has is shown, as a gap in the other, with
    // no warning, as with Revelation 12:18 (KJV ends the chapter at 17, BSB has 18).
    void aStartOneTranslationHasIsNotReported()
    {
        RangedSource source;
        const Verse john41{"JHN", 4, 1, 1, false, "4:1", "4:1", false};
        source.bibles["KJV"] = QList<Verse>{V(16, "A16"), V(17, "A17"), john41};
        source.bibles["BSB"] = QList<Verse>{V(16, "B16"), V(17, "B17"), V(18, "B18"), john41};
        const BudgetTextMeasure wide(200, 4, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:18-4:1"), source, {only("KJV"), only("BSB")},
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     wide);
        QVERIFY(e.song);
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
    }

    // Round 4: when both the start and the end are past the chapter's end, only the start is
    // reported (#340).
    void aRangePastBothEndsWarnsForTheStart()
    {
        RangedSource source;
        const QList<Verse> john4{Verse{"JHN", 4, 1, 1, false, "4:1", "4:1", false},
                                 Verse{"JHN", 4, 2, 2, false, "4:2", "4:2", false}};
        source.bibles["KJV"] = QList<Verse>{V(16, "A16"), V(17, "A17")} + john4;
        source.bibles["WEB"] = QList<Verse>{V(16, "B16"), V(17, "B17")} + john4;
        const BudgetTextMeasure wide(200, 4, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:40-4:99"), source, {only("KJV"), only("WEB")},
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     wide);
        QVERIFY(e.song);
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("starts past the end of John 3"), qPrintable(e.warnings[0]));
    }

    // Round 4: a merged verse that covers the start verse reaches it, so nothing is reported.
    void aMergedVerseCoveringTheStartReachesIt()
    {
        RangedSource source;
        const Verse merged{"JHN", 3, 35, 37, false, "35-37", "35-37", false};
        const Verse john41{"JHN", 4, 1, 1, false, "4:1", "4:1", false};
        source.bibles["KJV"] = QList<Verse>{V(34, "A34"), merged, john41};
        source.bibles["WEB"] = QList<Verse>{V(34, "B34"), merged, john41};
        const BudgetTextMeasure wide(200, 4, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:37-4:1"), source, {only("KJV"), only("WEB")},
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     wide);
        QVERIFY(e.song);
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));
    }

    // Review round 2: a range retried past a chapter's end keeps the psalm titles of the
    // chapters after its first, as the exact lookup does. Since #340, only a start past the end
    // is retried. A range with only its end past the chapter's end uses the exact lookup.
    void aRetriedRangeKeepsLaterPsalmTitles()
    {
        RangedSource source;
        for (int psalm : {22, 23, 24}) {
            source.bibles["KJV"] << Verse{"PSA", psalm, 0, 0, false, "Title", "Title", false};
            for (int v = 1; v <= 3; ++v)
                source.bibles["KJV"] << Verse{"PSA", psalm, v, v, false, "x", "x", false};
        }
        const auto titlesOf = [&](const VerseRange &range) {
            const PassageResult r = pairableVerses(source, "KJV", range);
            QList<int> titles;
            for (const Verse &v : r.passage.verses) {
                if (v.verse == 0)
                    titles << v.chapter;
            }
            return titles;
        };
        QVERIFY(pairableVerses(source, "KJV", VerseRange{"PSA", 22, 9, 24, 2}).ok());
        QCOMPARE(titlesOf(VerseRange{"PSA", 22, 9, 24, 2}), (QList<int>{23, 24}));
        QCOMPARE(titlesOf(VerseRange{"PSA", 22, 2, 24, 9}), (QList<int>{23, 24}));   // not 22: it starts at verse 2
        // Round 3: from verse 1, the first chapter's title stays too.
        QCOMPARE(titlesOf(VerseRange{"PSA", 22, 1, 24, 9}), (QList<int>{22, 23, 24}));
    }

    // Review round 2: side by side has two columns; a third translation isn't shown, and
    // the item says so.
    void sideBySideShowsTwoTranslations()
    {
        RangedSource source;
        for (const char *t : {"KJV", "WEB", "BSB"})
            source.bibles[t] = john3();
        const ScriptureExpansion e = expandScripture(item("John 3:16-18"), source,
                                                     {only("KJV"), only("WEB"), only("BSB")},
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     twoLines);
        QVERIFY(e.song);
        QCOMPARE(e.warnings.size(), 1);
        QVERIFY2(e.warnings[0].contains("BSB"), qPrintable(e.warnings[0]));
        for (const Group &g : e.song->groups)
            QCOMPARE(g.regionText["attribution_2"], QStringLiteral("WEB"));
    }

    // Review round 1: a translation with none of the passage falls back, and a fallback already
    // shown says so. With one translation left, the reading fills the screen, not half of it.
    void sideBySideWithOneTranslationLeftIsSingle()
    {
        RangedSource source;
        source.bibles["KJV"] = {Verse{"3JN", 1, 14, 14, false, "K14", "K14", false}};
        source.bibles["BSB"] = {Verse{"3JN", 1, 14, 14, false, "B14", "B14", false},
                                Verse{"3JN", 1, 15, 15, false, "B15", "B15", false}};
        const BudgetTextMeasure wide(80, 4, 0.1);
        const ScriptureExpansion e = expandScripture(item("3 John 1:15"), source,
                                                     {{{"KJV", "KJV"}, {"BSB", "BSB"}}, only("BSB")},
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     wide);
        QVERIFY(e.song);
        QCOMPARE(e.song->defaultTemplate, builtInScriptureTemplateId());
        QVERIFY(!e.song->groups[0].regionText.contains("main_2"));
        QCOMPARE(e.song->groups[0].regionText["main"], numbered({{15, "B15"}}));
        const QString warnings = e.warnings.join('\n');
        QVERIFY2(warnings.contains("KJV") && warnings.contains("already shown"), qPrintable(warnings));
    }

    // Review round 1: a verse whose longer translation is cut after a short first sentence
    // still starts with a word in the other column, so it doesn't look missing there.
    void aCutVersesFirstPartHasAWordInEveryColumn()
    {
        RangedSource source;
        source.bibles["KJV"] = {V(16, "Amen. Xxxxxxxxxxxxxxx yyyy.")};
        source.bibles["WEB"] = {V(16, "Bbbbbbbb cccccccc")};
        const BudgetTextMeasure narrow(24, 1, 0.1);
        const ScriptureExpansion e = expandScripture(item("John 3:16"), source, {only("KJV"), only("WEB")},
                                                     PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(),
                                                     narrow);
        QVERIFY(e.song);
        QCOMPARE(e.song->groups.size(), 2);
        QCOMPARE(e.song->groups[0].regionText["main"], numbered({{16, "Amen."}}));
        QCOMPARE(e.song->groups[0].regionText["main_2"], numbered({{16, "Bbbbbbbb"}}));
        QCOMPARE(e.song->groups[1].regionText["main_2"], QStringLiteral("cccccccc"));
    }

    // Review round 1: a song with a second column in a template without one says it's gone.
    void aSecondColumnTheTemplateCantShowIsReported()
    {
        RangedSource source;
        source.bibles["KJV"] = {V(16, "A sixteen")};
        source.bibles["WEB"] = {V(16, "B sixteen")};
        const BudgetTextMeasure wide(80, 4, 0.1);
        ScriptureExpansion e = expandScripture(item("John 3:16"), source, {only("KJV"), only("WEB")},
                                               PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(), wide);
        QVERIFY(e.song);
        e.song->defaultTemplate = builtInScriptureTemplateId();   // its template lost main_2
        const LiveItem live = liveItem(item("John 3:16"), e.song, templateSet({}), {});
        QVERIFY2(live.warnings.join(' ').contains("main_2"), qPrintable(live.warnings.join('\n')));
    }

    // A row spans a verse one translation merges, and the other's verses in it merge too.
    void aMergedVerseSpansItsRow()
    {
        Verse merged = V(1, "A one and two");
        merged.verseEnd = 2;
        const QList<Passage> p = pairVerses({{"KJV", {{merged, V(3, "A three")}}},
                                             {"WEB", {{V(1, "B one"), V(2, "B two"), V(3, "B three")}}}},
                                            {VerseRange{"JHN", 3, 1, 3, 3}});
        QCOMPARE(p.size(), 2);
        QCOMPARE(p[0].verses.size(), 2);
        QCOMPARE(p[1].verses.size(), 2);
        QCOMPARE(p[1].verses[0].text, QStringLiteral("B one B two"));
        QCOMPARE(p[1].verses[0].verseEnd, 2);
        QCOMPARE(p[0].verses[1].text, QStringLiteral("A three"));
        QCOMPARE(p[1].verses[1].verse, 3);
    }

    // Review #231 round 5: a break moved in Reflow applies in side by side and alternating,
    // and Reflow's rows are the first translation's, each on the song group it shows in.
    void movedBreaksAndReflowRowsInEachLayout()
    {
        RangedSource source;
        source.bibles["KJV"] = john3();
        source.bibles["WEB"] = john3();
        ServiceItem reading = item("John 3:16-18");
        QVERIFY(itempassage::setBreak(reading.passage, "JHN.3.17", SlideBreak::Before));
        const BudgetTextMeasure wide(200, 1, 0.1);   // the whole passage, but for the break

        const ScriptureExpansion paired = expandScripture(reading, source, {only("KJV"), only("WEB")},
                                                          PassageLayout::SideBySide, sideBySideOptions(),
                                                          noShrinkStyle(), wide);
        QVERIFY(paired.song);
        QCOMPARE(paired.song->groups.size(), 2);
        QCOMPARE(paired.song->groups[1].label, QStringLiteral("John 3:17–18"));
        QCOMPARE(paired.translations, (QStringList{"KJV", "WEB"}));
        QList<int> slides;
        for (const ReadingVerse &v : paired.verses)
            slides << v.slide;
        QCOMPARE(slides, (QList<int>{0, 1, 1}));

        const ScriptureExpansion turns = expandScripture(reading, source, {only("KJV"), only("WEB")},
                                                         PassageLayout::Alternating, ScriptureOptions{},
                                                         noShrinkStyle(), wide);
        QVERIFY(turns.song);
        QStringList labels;
        for (const Group &g : turns.song->groups)
            labels << g.label;
        QCOMPARE(labels, (QStringList{"John 3:16 (KJV)", "John 3:16 (WEB)", "John 3:17–18 (KJV)",
                                      "John 3:17–18 (WEB)"}));
        slides.clear();
        QStringList ids;
        for (const ReadingVerse &v : turns.verses) {
            slides << v.slide;
            ids << v.id;
        }
        QCOMPARE(ids, (QStringList{"JHN.3.16", "JHN.3.17", "JHN.3.18"}));
        QCOMPARE(slides, (QList<int>{0, 2, 2}));   // the KJV turns
    }

    // Review #231 round 6: what shows for each translation picked, so the Reading tab names a
    // fallback only where one stands in. ESV can't show, so BSB stands in for it; WEB is
    // past side by side's two columns, so nothing shows for it.
    void whatShowsForEachTranslationPicked()
    {
        RangedSource source;
        source.bibles["KJV"] = john3();
        source.bibles["BSB"] = john3();
        source.bibles["WEB"] = john3();
        const ScriptureExpansion e =
            expandScripture(item("John 3:16"), source, {only("KJV"), {{"ESV", "ESV"}, {"BSB", "BSB"}}, only("WEB")},
                            PassageLayout::SideBySide, sideBySideOptions(), noShrinkStyle(), oneLine);
        QVERIFY(e.song);
        QCOMPARE(e.translations, (QStringList{"KJV", "BSB", QString()}));
    }

    // Overlapping ranges show as written in every layout (#307). The second range shows the
    // shared verses again. sameVerses joins the ranges only to compare references (#297).
    void overlappingRangesRepeatAsWritten_data()
    {
        QTest::addColumn<int>("layout");
        QTest::newRow("single") << int(PassageLayout::Single);
        QTest::newRow("side by side") << int(PassageLayout::SideBySide);
        QTest::newRow("alternating") << int(PassageLayout::Alternating);
    }

    void overlappingRangesRepeatAsWritten()
    {
        QFETCH(int, layout);
        RangedSource source;
        for (int n = 16; n <= 20; ++n) {
            source.bibles["KJV"] << V(n, QStringLiteral("K%1").arg(n));
            source.bibles["WEB"] << V(n, QStringLiteral("W%1").arg(n));
        }
        const QList<QList<ScriptureTranslation>> shown = PassageLayout(layout) == PassageLayout::Single
            ? QList<QList<ScriptureTranslation>>{only("KJV")}
            : QList<QList<ScriptureTranslation>>{only("KJV"), only("WEB")};
        const ScriptureExpansion e = expandScripture(item("John 3:16-18; 3:17-20"), source, shown,
                                                     PassageLayout(layout), sideBySideOptions(), noShrinkStyle(),
                                                     twoLines);
        QVERIFY2(e.song, qPrintable(e.warnings.join('\n')));
        QVERIFY2(e.warnings.isEmpty(), qPrintable(e.warnings.join('\n')));

        const QStringList asWritten{"16", "17", "18", "17", "18", "19", "20"};
        QStringList listed;
        for (const ReadingVerse &v : e.verses)
            listed << v.number;
        QCOMPARE(listed, asWritten);

        // Each translation's verses, in the order its slides show them.
        QHash<QString, QStringList> onSlides;
        static const QRegularExpression verseText(QStringLiteral("\\b([KW])(\\d+)\\b"));
        for (const Group &g : e.song->groups)
            for (const QString &slide : g.slides)
                for (const QRegularExpressionMatch &m : verseText.globalMatch(slide))
                    onSlides[m.captured(1)] << m.captured(2);
        QCOMPARE(onSlides.value("K"), asWritten);
        if (PassageLayout(layout) != PassageLayout::Single)
            QCOMPARE(onSlides.value("W"), asWritten);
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

QTEST_GUILESS_MAIN(PassageLayoutsTest)
#include "tst_scripturelayouts.moc"
