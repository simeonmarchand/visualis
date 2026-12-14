#include "ui/servicegridsettings.h"

#include <QSettings>
#include <QSignalSpy>
#include <QtTest>

// How Show mode's service grid is shown (#410). The app keeps the view and the minimum tile width
// from one run to the next.
class ServiceGridSettingsTest : public QObject
{
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }

    void aFirstRunShowsTheGridAtTheUsualSize()
    {
        ServiceGridSettings settings;
        QCOMPARE(settings.view(), ServiceGridSettings::Grid);
        QCOMPARE(settings.tileWidth(), 220);
    }

    void theViewAndSizeComeBackNextRun()
    {
        {
            ServiceGridSettings settings;
            settings.setView(ServiceGridSettings::Text);
            settings.setTileWidth(300);
        }
        ServiceGridSettings next;
        QCOMPARE(next.view(), ServiceGridSettings::Text);
        QCOMPARE(next.tileWidth(), 300);
    }

    // A drag sets the width many times a second. The width is saved once the operator stops
    // dragging, without waiting for quit.
    void aDraggedWidthIsSavedOnceItSettles()
    {
        ServiceGridSettings settings;
        for (int width = 200; width <= 300; width += 10)
            settings.setTileWidth(width);
        QCOMPARE(settings.tileWidth(), 300);
        QVERIFY(!QSettings().contains("show/service-tile-width"));
        QTRY_COMPARE(QSettings().value("show/service-tile-width").toInt(), 300);
    }

    // The slider's range is the only valid range. A width outside it is clamped to the nearest end.
    void aWidthOutsideTheRangeIsHeldToIt()
    {
        ServiceGridSettings settings;
        settings.setTileWidth(10);
        QCOMPARE(settings.tileWidth(), 160);
        settings.setTileWidth(5000);
        QCOMPARE(settings.tileWidth(), 340);
    }

    // A hand-edited or older settings file never leaves the grid unusable.
    void unreadableSettingsFallBackToTheGrid()
    {
        QSettings().setValue("show/service-view", "carousel");
        QSettings().setValue("show/service-tile-width", "wide");
        ServiceGridSettings settings;
        QCOMPARE(settings.view(), ServiceGridSettings::Grid);
        QCOMPARE(settings.tileWidth(), 220);

        QSettings().setValue("show/service-tile-width", 9000);
        QCOMPARE(ServiceGridSettings().tileWidth(), 340);
    }

    // QML can pass any number for an enum.
    void aViewThatIsntOneIsIgnored()
    {
        ServiceGridSettings settings;
        settings.setView(ServiceGridSettings::View(7));
        QCOMPARE(settings.view(), ServiceGridSettings::Grid);
        QVERIFY(!QSettings().contains("show/service-view"));
    }

    void onlyARealChangeSignals()
    {
        ServiceGridSettings settings;
        QSignalSpy view(&settings, &ServiceGridSettings::viewChanged);
        QSignalSpy width(&settings, &ServiceGridSettings::tileWidthChanged);
        settings.setView(ServiceGridSettings::Grid);
        settings.setTileWidth(220);
        settings.setTileWidth(100);
        settings.setTileWidth(150);   // held to 160 again
        QCOMPARE(view.count(), 0);
        QCOMPARE(width.count(), 1);
        settings.setView(ServiceGridSettings::List);
        QCOMPARE(view.count(), 1);
    }
};

QTEST_GUILESS_MAIN(ServiceGridSettingsTest)
#include "tst_servicegridsettings.moc"
