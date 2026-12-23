#include "ui/mediapanesettings.h"

#include <QSettings>
#include <QSignalSpy>
#include <QtTest>

// Tests how the media pane shows its files (#575). This Mac keeps the view and the minimum tile width from
// one run to the next. tst_viewsetting covers the saving rules.
class MediaPaneSettingsTest : public QObject
{
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }

    void aFirstRunShowsTheGridAtTheUsualSize()
    {
        MediaPaneSettings settings;
        QCOMPARE(settings.view(), MediaPaneSettings::Grid);
        QCOMPARE(settings.tileWidth(), 100);
    }

    // The names in the settings file stay the same, so an update keeps the operator's choice.
    void theViewAndSizeComeBackNextRun()
    {
        {
            MediaPaneSettings settings;
            settings.setView(MediaPaneSettings::List);
            settings.setTileWidth(180);
        }
        QCOMPARE(QSettings().value("media/view").toString(), QStringLiteral("List"));
        QCOMPARE(QSettings().value("media/tile-width").toInt(), 180);
        MediaPaneSettings next;
        QCOMPARE(next.view(), MediaPaneSettings::List);
        QCOMPARE(next.tileWidth(), 180);
    }

    void aWidthOutsideTheRangeIsHeldToIt()
    {
        MediaPaneSettings settings;
        settings.setTileWidth(1);
        QCOMPARE(settings.tileWidth(), 80);
        settings.setTileWidth(5000);
        QCOMPARE(settings.tileWidth(), 200);
    }

    void onlyARealChangeSignals()
    {
        MediaPaneSettings settings;
        QSignalSpy view(&settings, &MediaPaneSettings::viewChanged);
        QSignalSpy width(&settings, &MediaPaneSettings::tileWidthChanged);
        settings.setView(MediaPaneSettings::Grid);
        settings.setView(MediaPaneSettings::View(7));
        settings.setTileWidth(100);
        QCOMPARE(view.count() + width.count(), 0);
        settings.setView(MediaPaneSettings::List);
        settings.setTileWidth(180);
        QCOMPARE(view.count(), 1);
        QCOMPARE(width.count(), 1);
    }
};

QTEST_GUILESS_MAIN(MediaPaneSettingsTest)
#include "tst_mediapanesettings.moc"
