#include "ui/viewsetting.h"

#include <QSettings>
#include <QtTest>

// Tests the saving rules that the panes' view settings share (#410, #575). tst_servicegridsettings and
// tst_mediapanesettings cover each pane's keys, range and first run.
class ViewSettingTest : public QObject
{
    Q_OBJECT

public:
    enum View { Grid, List, Text };
    Q_ENUM(View)

private slots:
    void init() { QSettings().clear(); }

    // A person can read the settings file, and renumbering the enum doesn't change the saved view.
    void aViewIsSavedByName()
    {
        ViewSetting<View> view("view", Grid);
        QCOMPARE(view.value(), Grid);
        QVERIFY(view.set(Text));
        QCOMPARE(view.value(), Text);
        QCOMPARE(QSettings().value("view").toString(), QStringLiteral("Text"));
        QCOMPARE(ViewSetting<View>("view", Grid).value(), Text);
        QVERIFY(!view.set(Text));   // no change
    }

    // QML can pass any number for an enum, and a person can edit the settings file.
    void aViewThatIsntOneIsIgnored()
    {
        QSettings().setValue("view", "carousel");
        ViewSetting<View> view("view", List);
        QCOMPARE(view.value(), List);
        QVERIFY(!view.set(View(7)));
        QCOMPARE(view.value(), List);
        QCOMPARE(QSettings().value("view").toString(), QStringLiteral("carousel"));
    }

    // A drag sets the width many times a second. The width is saved once the operator stops
    // dragging, without waiting for the app to quit.
    void aDraggedWidthIsSavedOnceItSettles()
    {
        TileWidthSetting width("width", 160, 340, 220);
        QCOMPARE(width.value(), 220);
        for (int w = 200; w <= 300; w += 10)
            QVERIFY(width.set(w));
        QCOMPARE(width.value(), 300);
        QVERIFY(!QSettings().contains("width"));
        QTRY_COMPARE(QSettings().value("width").toInt(), 300);
    }

    void aWidthNotSavedYetIsSavedAtQuit()
    {
        TileWidthSetting("width", 160, 340, 220).set(300);
        QCOMPARE(TileWidthSetting("width", 160, 340, 220).value(), 300);
    }

    // The slider's range is the only valid range. A width outside it is clamped to the nearest end.
    void aWidthOutsideTheRangeIsHeldToIt()
    {
        TileWidthSetting width("width", 160, 340, 220);
        QVERIFY(width.set(10));
        QCOMPARE(width.value(), 160);
        QVERIFY(!width.set(150));   // held to 160 again
        QVERIFY(width.set(5000));
        QCOMPARE(width.value(), 340);
    }

    // A hand-edited or older settings file never makes a grid unusable.
    void anUnreadableWidthFallsBackToTheUsualOne()
    {
        QSettings().setValue("width", "wide");
        QCOMPARE(TileWidthSetting("width", 160, 340, 220).value(), 220);
        QSettings().setValue("width", 9000);
        QCOMPARE(TileWidthSetting("width", 160, 340, 220).value(), 340);
    }
};

QTEST_GUILESS_MAIN(ViewSettingTest)
#include "tst_viewsetting.moc"
