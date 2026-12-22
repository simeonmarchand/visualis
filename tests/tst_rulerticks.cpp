#include "ui/rulerticks.h"

#include <QtTest>

#include <limits>

// Tests which ticks and labels the slide canvas's rulers show (#406).
class RulerTicksTest : public QObject
{
    Q_OBJECT

private slots:
    void theSpacingFollowsTheZoom_data()
    {
        QTest::addColumn<double>("scale");
        QTest::addColumn<double>("step");
        QTest::addColumn<int>("perLabel");
        QTest::newRow("fit in the narrowest pane") << 0.158 << 100.0 << 5;   // labels at 0, 500, 1000...
        QTest::newRow("fit on a laptop") << 0.45 << 50.0 << 4;               // 0, 200, 400...
        QTest::newRow("50%") << 0.5 << 50.0 << 4;
        QTest::newRow("75%") << 0.75 << 10.0 << 10;                          // 0, 100, 200...
        QTest::newRow("100%") << 1.0 << 10.0 << 10;
        QTest::newRow("125%") << 1.25 << 10.0 << 5;                          // 0, 50, 100...
    }

    void theSpacingFollowsTheZoom()
    {
        QFETCH(double, scale);
        const RulerTicks ticks = RulerScale::ticks(scale, 0, 1920);
        QTEST(ticks.step, "step");
        QTEST(ticks.perLabel, "perLabel");
    }

    // The widest label, "-1000", is about 40 px wide.
    void labelsAndTicksNeverCrowd()
    {
        for (double scale = 0.02; scale < 20; scale *= 1.01) {
            const RulerTicks ticks = RulerScale::ticks(scale, 0, 1920);
            const double tickPx = ticks.step * scale;
            QVERIFY2(tickPx >= 5, qPrintable(QString::number(scale)));
            QVERIFY2(tickPx * ticks.perLabel >= 60, qPrintable(QString::number(scale)));
            QCOMPARE(ticks.step, std::round(ticks.step));   // whole reference pixels, like the readout
        }
    }

    // The ruler continues past the slide's edges, and 0 is still a labeled tick.
    void theTicksCoverTheRangeAroundZero()
    {
        QCOMPARE(RulerScale::ticks(1, -28, 1948), (RulerTicks{10, 10, -2, 197}));   // -20 to 1940
        QCOMPARE(RulerScale::ticks(1, -30, 30), (RulerTicks{10, 10, -3, 7}));       // both ends included
        QCOMPARE(RulerScale::ticks(1, 11, 19).count, 0);                            // between two ticks
    }

    // The canvas has no size before its first layout.
    void aCanvasWithNoSizeHasNoTicks()
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        for (const double scale : {0.0, -1.0, nan, inf})
            QCOMPARE(RulerScale::ticks(scale, 0, 1920), RulerTicks());
        QCOMPARE(RulerScale::ticks(1, 100, 0), RulerTicks());
        QCOMPARE(RulerScale::ticks(1, nan, 1920), RulerTicks());
        QCOMPARE(RulerScale::ticks(1, 0, inf), RulerTicks());
    }
};

QTEST_MAIN(RulerTicksTest)
#include "tst_rulerticks.moc"
