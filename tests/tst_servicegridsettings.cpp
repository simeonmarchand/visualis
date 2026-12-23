#include "ui/servicegridsettings.h"

#include <QSettings>
#include <QSignalSpy>
#include <QtTest>

// How Show mode's service grid is shown (#410). The app keeps the view and the minimum tile width
// from one run to the next. tst_viewsetting covers the saving rules.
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

    // The names in the settings file stay the same, so an update keeps the operator's choice.
    void theViewAndSizeComeBackNextRun()
    {
        {
            ServiceGridSettings settings;
            settings.setView(ServiceGridSettings::Text);
            settings.setTileWidth(300);
        }
        QCOMPARE(QSettings().value("show/service-view").toString(), QStringLiteral("Text"));
        QCOMPARE(QSettings().value("show/service-tile-width").toInt(), 300);
        ServiceGridSettings next;
        QCOMPARE(next.view(), ServiceGridSettings::Text);
        QCOMPARE(next.tileWidth(), 300);
    }

    void aWidthOutsideTheRangeIsHeldToIt()
    {
        ServiceGridSettings settings;
        settings.setTileWidth(1);
        QCOMPARE(settings.tileWidth(), 160);
        settings.setTileWidth(5000);
        QCOMPARE(settings.tileWidth(), 340);
    }

    void onlyARealChangeSignals()
    {
        ServiceGridSettings settings;
        QSignalSpy view(&settings, &ServiceGridSettings::viewChanged);
        QSignalSpy width(&settings, &ServiceGridSettings::tileWidthChanged);
        settings.setView(ServiceGridSettings::Grid);
        settings.setView(ServiceGridSettings::View(7));
        settings.setTileWidth(220);
        QCOMPARE(view.count() + width.count(), 0);
        settings.setView(ServiceGridSettings::List);
        settings.setTileWidth(300);
        QCOMPARE(view.count(), 1);
        QCOMPARE(width.count(), 1);
    }
};

QTEST_GUILESS_MAIN(ServiceGridSettingsTest)
#include "tst_servicegridsettings.moc"
