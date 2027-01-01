#include "template/boxcopy.h"
#include "template/boxgeometry.h"
#include "template/templatejson.h"

#include <QSet>
#include <QtTest>

using namespace visualis;

namespace {

TextRegion textBox(const QString &id, const QString &name, const QRectF &frame)
{
    TextRegion r{id, name, {}, {}, RegionSource::FixedText};
    r.style.frame = frame;
    return r;
}

Template templateWith(const QRectF &frame)
{
    Template t = builtInLyricsTemplate();
    t.regions << textBox("text", "Text", frame);
    return t;
}

// The places of `t`'s text boxes, each once, rounded to a pixel or so.
qsizetype placesTaken(const Template &t)
{
    QSet<QString> places;
    for (const TextRegion &r : t.regions) {
        if (r.id != kMainRegionId)
            places << QStringLiteral("%1 %2").arg(r.style.frame.x(), 0, 'f', 3).arg(r.style.frame.y(), 0, 'f', 3);
    }
    return places.size();
}

} // namespace

// Tests the rules for copying a box (#642). tst_templateeditor tests the commands.
class BoxCopyTest : public QObject
{
    Q_OBJECT

private slots:
    void aCopyGoesToTheNearestFreePlace()
    {
        const QRectF box(0.1, 0.2, 0.3, 0.1);
        QCOMPARE(freeFrameNear(box, 0, {}), box);
        QCOMPARE(freeFrameNear(box, 0, {QRectF(0.1, 0.2, 0.3, 0.2)}), box);   // a taller box there doesn't hide it
        QCOMPARE(freeFrameNear(box, 0, {box}), QRectF(0.12, 0.22, 0.3, 0.1));
        QCOMPARE(freeFrameNear(box, 0, {box, QRectF(0.12, 0.22, 0.3, 0.1)}), QRectF(0.14, 0.24, 0.3, 0.1));

        // On an axis without room it goes the other way, or as far as it can.
        const QRectF corner(0.7, 0.9, 0.3, 0.1);
        QCOMPARE(freeFrameNear(corner, 0, {corner}), QRectF(0.68, 0.88, 0.3, 0.1));
        const QRectF right(0.7, 0.2, 0.3, 0.1);
        QCOMPARE(freeFrameNear(right, 0, {right}), QRectF(0.68, 0.22, 0.3, 0.1));
        const QRectF strip(0, 0.9, 1, 0.1);
        QCOMPARE(freeFrameNear(strip, 0, {strip}), QRectF(0, 0.88, 1, 0.1));
        const QRectF wide(0.002, 0, 0.99, 1);
        QCOMPARE(freeFrameNear(wide, 0, {wide}), QRectF(0.01, 0, 0.99, 1));
        // A turned box can stick out past the edge.
        QCOMPARE(freeFrameNear(corner, 45, {corner}), QRectF(0.72, 0.92, 0.3, 0.1));
        // When the way right and down is full, it goes back past the start.
        const QRectF beside(0.68, 0.88, 0.3, 0.1);
        QCOMPARE(freeFrameNear(beside, 0, {beside, corner}), QRectF(0.66, 0.86, 0.3, 0.1));

        const QRectF thirds(1.0 / 3, 0.1, 2.0 / 3, 0.9);
        QVERIFY(frameAllowed(freeFrameNear(thirds, 0, {thirds}), 0));
    }

    // A box that fills the slide has nowhere to go.
    void aFullSlideBoxsCopyStaysOnIt()
    {
        const QRectF slide(0, 0, 1, 1);
        QCOMPARE(freeFrameNear(slide, 0, {slide}), slide);
        Template t = templateWith(slide);
        QCOMPARE(insertCopy(t, *copiedBox(t, "text"), 2), QStringLiteral("text2"));
        QCOMPARE(t.region("text2")->style.frame, slide);
    }

    // Duplicate copies the newest box each time, and Paste the same one. Either way, a template can fill up with copies
    // that all show.
    void everyCopyUpToTheLimitHasItsOwnPlace_data()
    {
        QTest::addColumn<QRectF>("frame");
        QTest::newRow("middle") << QRectF(0.35, 0.4, 0.3, 0.2);
        QTest::newRow("bottom right") << QRectF(0.7, 0.9, 0.3, 0.1);
        QTest::newRow("top left") << QRectF(0, 0, 0.3, 0.1);
        QTest::newRow("strip along the bottom") << QRectF(0, 0.9, 1, 0.1);
        QTest::newRow("a third of a slide") << QRectF(1.0 / 3, 1.0 / 3, 1.0 / 3, 1.0 / 3);
    }
    void everyCopyUpToTheLimitHasItsOwnPlace()
    {
        QFETCH(QRectF, frame);
        for (const bool pasted : {false, true}) {
            Template t = templateWith(frame);
            CopiedBox box = *copiedBox(t, "text");
            while (limitRefusal(t).isEmpty()) {
                const QString id = insertCopy(t, box, t.regions.size());
                QVERIFY(frameAllowed(t.region(id)->style.frame, 0));
                if (!pasted)
                    box = *copiedBox(t, id);
            }
            QCOMPARE(t.regions.size(), 32);
            QCOMPARE(placesTaken(t), 31);   // every box but "main"
            QCOMPARE(copyRefusal(t, box), QStringLiteral("A template can have at most 32 boxes."));
        }
    }

    void idsAndNamesCountOnFromTheirOwnNumber()
    {
        Template t = templateWith(QRectF(0, 0, 0.1, 0.1));
        QCOMPARE(freeRegionId(t, "clock"), QStringLiteral("clock"));
        QCOMPARE(freeRegionId(t, "text"), QStringLiteral("text2"));
        QCOMPARE(freeRegionName(t, "Text"), QStringLiteral("Text 2"));
        t.regions << textBox("text2", "Psalm 23", {}) << textBox("text3", "Room2", {}) << textBox("7", "7", {});
        QCOMPARE(freeRegionId(t, "text"), QStringLiteral("text4"));
        QCOMPARE(freeRegionId(t, "text2"), QStringLiteral("text4"));
        QCOMPARE(freeRegionId(t, "7"), QStringLiteral("72"));
        QCOMPARE(freeRegionName(t, "Psalm 23"), QStringLiteral("Psalm 24"));
        QCOMPARE(freeRegionName(t, "Room2"), QStringLiteral("Room2 2"));
        const QString longest(templatelimits::kTextLength, 'n');
        t.regions << textBox(longest, longest, {});
        QCOMPARE(freeRegionId(t, longest), longest.chopped(1) + '2');
        QCOMPARE(freeRegionName(t, longest), longest.chopped(2) + " 2");
    }

    void whichBoxesATemplateTakes()
    {
        const Template lyrics = builtInLyricsTemplate(), scripture = builtInScriptureTemplate(), stage = builtInStageTemplate();
        const CopiedBox text = *copiedBox(templateWith(QRectF(0, 0, 0.1, 0.1)), "text");
        for (const Template &t : builtInTemplates())
            QCOMPARE(copyRefusal(t, text), QString());
        const CopiedBox clock = *copiedBox(stage, "clock");
        QCOMPARE(copyRefusal(stage, clock), QString());
        QCOMPARE(copyRefusal(lyrics, clock), QStringLiteral("Only a stage box can show \"Clock\"."));
        CopiedBox later = clock;
        later.region.source = RegionSource::Unknown;
        QVERIFY(copyRefusal(stage, later).contains("later version"));

        const CopiedBox main = *copiedBox(lyrics, "main"), reference = *copiedBox(scripture, "reference");
        QCOMPARE(copyRefusal(stage, main), QString());   // it shows the current slide there
        QVERIFY(copyRefusal(scripture, main).contains("only one"));
        QVERIFY(copyRefusal(scripture, reference).contains("only one"));
        QVERIFY(copyRefusal(lyrics, reference).contains("can't show"));
        QVERIFY(copyRefusal(stage, reference).contains("can't show"));
        Template without = scripture;
        without.regions.removeIf([](const TextRegion &r) { return r.id == kReferenceRegionId; });
        QCOMPARE(copyRefusal(without, reference), QString());
    }
};

QTEST_APPLESS_MAIN(BoxCopyTest)
#include "tst_boxcopy.moc"
