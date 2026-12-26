#include "output/outputmasks.h"

#include <QSettings>
#include <QSignalSpy>
#include <QtTest>

#include <limits>

// Tests the masks' settings (#436): their limits, what is saved, and what a damaged setting does.
// tst_maskdrawing checks what the outputs draw.
class OutputMaskTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup() { QSettings().clear(); }

    void noOutputHasAMaskAtFirst()
    {
        const OutputMasks masks;
        QCOMPARE(masks.maskedRoles(), QStringList());
        for (const char *role : {"audience", "stage"}) {
            QCOMPARE(value(masks, role, "shape"), int(OutputMasks::Off));
            QCOMPARE(sides(masks, role), QList<double>({0, 0, 0, 0}));
            QCOMPARE(value(masks, role, "corner"), 10);
        }
    }

    // The operator sets a mask up once for the room, and a relaunch keeps it.
    void aMaskIsKeptForTheNextLaunch()
    {
        {
            OutputMasks masks;
            QSignalSpy changed(&masks, &OutputMasks::changed);
            masks.setShape("audience", OutputMasks::RoundedRectangle);
            masks.setSize("audience", OutputMasks::Left, 1);
            masks.setSize("audience", OutputMasks::Right, 2.5);
            masks.setSize("audience", OutputMasks::Top, 3);
            masks.setSize("audience", OutputMasks::Bottom, 4.5);
            masks.setSize("audience", OutputMasks::Corner, 20);
            QCOMPARE(changed.count(), 6);
        }
        const OutputMasks later;
        QCOMPARE(value(later, "audience", "shape"), int(OutputMasks::RoundedRectangle));
        QCOMPARE(sides(later, "audience"), QList<double>({1, 2.5, 3, 4.5}));
        QCOMPARE(value(later, "audience", "corner"), 20);
        QCOMPARE(QSettings().value("outputs/audience-mask/shape").toString(), QStringLiteral("RoundedRectangle"));
    }

    // A held button changes a size many times a second. The size is saved once it stops changing, without
    // waiting for the app to quit.
    void aHeldButtonIsSavedOnceItSettles()
    {
        OutputMasks masks;
        for (double percent = 0.5; percent <= 10; percent += 0.5)
            masks.setSize("stage", OutputMasks::Top, percent);
        QCOMPARE(sides(masks, "stage"), QList<double>({0, 0, 10, 0}));
        QVERIFY(!QSettings().contains("outputs/stage-mask/top"));
        QTRY_COMPARE(QSettings().value("outputs/stage-mask/top").toDouble(), 10);
    }

    void theTwoOutputsHaveTheirOwnMasks()
    {
        OutputMasks masks;
        masks.setShape("audience", OutputMasks::Ellipse);
        masks.setSize("audience", OutputMasks::Left, 5);
        QCOMPARE(masks.maskedRoles(), QStringList{"audience"});
        QCOMPARE(sides(masks, "stage"), QList<double>({0, 0, 0, 0}));
        masks.setShape("stage", OutputMasks::Rectangle);
        masks.setSize("stage", OutputMasks::Left, 7);
        QCOMPARE(masks.maskedRoles(), QStringList({"audience", "stage"}));
        QCOMPARE(value(masks, "audience", "shape"), int(OutputMasks::Ellipse));
        QCOMPARE(value(masks, "audience", "left"), 5);
    }

    // Each side stops at 45 %, so at least a tenth of the output's width and height is visible.
    void aSizeIsHeldToItsLimitsAndStep_data()
    {
        QTest::addColumn<double>("given");
        QTest::addColumn<double>("side");
        QTest::addColumn<double>("corner");
        QTest::newRow("too large") << 80.0 << 45.0 << 50.0;
        QTest::newRow("negative") << -5.0 << 0.0 << 1.0;
        QTest::newRow("zero") << 0.0 << 0.0 << 1.0;
        QTest::newRow("between two steps") << 3.3 << 3.5 << 3.5;
        QTest::newRow("just under a step") << 7.2 << 7.0 << 7.0;
    }
    void aSizeIsHeldToItsLimitsAndStep()
    {
        QFETCH(double, given);
        QFETCH(double, side);
        QFETCH(double, corner);
        OutputMasks masks;
        for (const auto s : {OutputMasks::Left, OutputMasks::Right, OutputMasks::Top, OutputMasks::Bottom})
            masks.setSize("audience", s, given);
        masks.setSize("audience", OutputMasks::Corner, given);
        QCOMPARE(sides(masks, "audience"), QList<double>({side, side, side, side}));
        QCOMPARE(value(masks, "audience", "corner"), corner);
    }

    void offKeepsTheSizes()
    {
        OutputMasks masks;
        masks.setShape("audience", OutputMasks::Ellipse);
        masks.setSize("audience", OutputMasks::Bottom, 12);
        masks.setShape("audience", OutputMasks::Off);
        QCOMPARE(masks.maskedRoles(), QStringList());
        QCOMPARE(sides(masks, "audience"), QList<double>({0, 0, 0, 12}));
    }

    void resetPutsTheSizesBackAndKeepsTheShape()
    {
        OutputMasks masks;
        for (const char *role : {"audience", "stage"}) {
            masks.setShape(role, OutputMasks::RoundedRectangle);
            masks.setSize(role, OutputMasks::Right, 12);
            masks.setSize(role, OutputMasks::Corner, 30);
        }
        masks.resetSizes("audience");
        QCOMPARE(value(masks, "audience", "shape"), int(OutputMasks::RoundedRectangle));
        QCOMPARE(sides(masks, "audience"), QList<double>({0, 0, 0, 0}));
        QCOMPARE(value(masks, "audience", "corner"), 10);
        QCOMPARE(value(masks, "stage", "right"), 12);
        QCOMPARE(value(masks, "stage", "corner"), 30);
    }

    // Setting the current value again emits no change signal, so the outputs don't redraw.
    void settingTheSameValueSignalsNothing()
    {
        OutputMasks masks;
        masks.setSize("audience", OutputMasks::Left, 45);
        QSignalSpy changed(&masks, &OutputMasks::changed);
        masks.setSize("audience", OutputMasks::Left, 60);
        masks.setShape("audience", OutputMasks::Off);
        masks.setSize("audience", OutputMasks::Corner, 10.1);
        masks.resetSizes("stage");
        QCOMPARE(changed.count(), 0);
    }

    // The livestream can't have a mask, because black over the key color would show in the stream.
    void onlyTheAudienceAndTheStageCanHaveOne()
    {
        OutputMasks masks;
        QSignalSpy changed(&masks, &OutputMasks::changed);
        for (const char *role : {"livestream", "lobby", ""}) {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("no mask"));
            masks.setShape(role, OutputMasks::Rectangle);
        }
        QCOMPARE(changed.count(), 0);
        QCOMPARE(masks.maskedRoles(), QStringList());
        QCOMPARE(masks.roles(), QStringList({"audience", "stage"}));
        QCOMPARE(masks.masks().keys(), masks.roles());
    }

    void aValueThatIsntOneIsRefused()
    {
        OutputMasks masks;
        masks.setSize("audience", OutputMasks::Left, 5);
        QSignalSpy changed(&masks, &OutputMasks::changed);
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("not a mask's shape"));
        masks.setShape("audience", OutputMasks::Shape(9));
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression("not a mask's size"));
        masks.setSize("audience", OutputMasks::Size(5), 5);
        for (const double bad : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("not a mask's size"));
            masks.setSize("audience", OutputMasks::Left, bad);
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression("not a mask's size"));
            masks.setSize("audience", OutputMasks::Corner, bad);
        }
        QCOMPARE(changed.count(), 0);
        QCOMPARE(value(masks, "audience", "left"), 5);
    }

    // A damaged setting never hides more than a mask can. A setting that can't be read hides nothing.
    void aDamagedSettingFallsBackToNoMask()
    {
        QSettings settings;
        settings.setValue("outputs/audience-mask/shape", "Star");
        settings.setValue("outputs/audience-mask/left", "wide");
        settings.setValue("outputs/audience-mask/right", 400);
        settings.setValue("outputs/audience-mask/top", "nan");
        settings.setValue("outputs/audience-mask/bottom", -3);
        settings.setValue("outputs/audience-mask/corner", "round");
        settings.setValue("outputs/stage-mask/shape", "Ellipse");
        settings.setValue("outputs/livestream-mask/shape", "Ellipse");
        for (const char *what : {"Star", "wide", "nan", "round"})
            QTest::ignoreMessage(QtWarningMsg, QRegularExpression(what));
        const OutputMasks masks;
        QCOMPARE(value(masks, "audience", "shape"), int(OutputMasks::Off));
        QCOMPARE(sides(masks, "audience"), QList<double>({0, 45, 0, 0}));
        QCOMPARE(value(masks, "audience", "corner"), 10);
        QCOMPARE(masks.maskedRoles(), QStringList{"stage"});
    }

private:
    static double value(const OutputMasks &masks, const QString &role, const QString &name)
    {
        return masks.masks().value(role).toMap().value(name, -1).toDouble();
    }
    // The left, right, top and bottom sides.
    static QList<double> sides(const OutputMasks &masks, const QString &role)
    {
        return {value(masks, role, "left"), value(masks, role, "right"), value(masks, role, "top"), value(masks, role, "bottom")};
    }
};

QTEST_GUILESS_MAIN(OutputMaskTest)
#include "tst_outputmask.moc"
