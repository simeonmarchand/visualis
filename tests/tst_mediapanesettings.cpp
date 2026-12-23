#include "ui/mediapanesettings.h"

#include <QSettings>
#include <QSignalSpy>
#include <QtTest>

// How the media pane shows its files (#575): the view and tile size it remembers on this Mac, and
// where its tiles go. tst_servicegridsettings covers the details of saving that both classes share.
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

    void theViewAndSizeComeBackNextRun()
    {
        {
            MediaPaneSettings settings;
            settings.setView(MediaPaneSettings::List);
            settings.setTileWidth(180);
        }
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

    // QML can pass any number for an enum, and a person can edit the settings file.
    void aViewThatIsntOneIsIgnored()
    {
        QSettings().setValue("media/view", "carousel");
        MediaPaneSettings settings;
        QCOMPARE(settings.view(), MediaPaneSettings::Grid);
        settings.setView(MediaPaneSettings::View(7));
        QCOMPARE(settings.view(), MediaPaneSettings::Grid);
    }

    void onlyARealChangeSignals()
    {
        MediaPaneSettings settings;
        QSignalSpy view(&settings, &MediaPaneSettings::viewChanged);
        QSignalSpy width(&settings, &MediaPaneSettings::tileWidthChanged);
        settings.setView(MediaPaneSettings::Grid);
        settings.setTileWidth(100);
        QCOMPARE(view.count() + width.count(), 0);
        settings.setView(MediaPaneSettings::List);
        settings.setTileWidth(120);
        QCOMPARE(view.count(), 1);
        QCOMPARE(width.count(), 1);
    }

    // The size is a minimum: as many columns as fit, and always at least one.
    void asManyColumnsAsFitFillThePane_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("tileWidth");
        QTest::addColumn<int>("columns");
        QTest::newRow("the pane's usual width") << 262 << 100 << 2;
        QTest::newRow("the pane's narrowest width") << 212 << 100 << 2;
        QTest::newRow("just enough for three") << 300 << 100 << 3;
        QTest::newRow("one pixel short of three") << 299 << 100 << 2;
        QTest::newRow("smallest tiles") << 262 << 80 << 3;
        QTest::newRow("largest tiles") << 262 << 200 << 1;
        QTest::newRow("a tile wider than the pane") << 212 << 260 << 1;
        QTest::newRow("a pane not laid out yet") << 0 << 100 << 1;
    }
    void asManyColumnsAsFitFillThePane()
    {
        QFETCH(int, width);
        QFETCH(int, tileWidth);
        QTEST(MediaPaneSettings::columnsFor(width, tileWidth), "columns");
    }

    // A file keeps its distance from the top of the view when its row moves, as far as the whole
    // row stays in view and the content reaches.
    void aKeptFileStaysWhereItWas_data()
    {
        QTest::addColumn<qreal>("rowTop");
        QTest::addColumn<qreal>("offset");
        QTest::addColumn<qreal>("scrolled");
        // Rows of 40 in a view of 400, with 2000 of content.
        QTest::newRow("same distance from the top") << 1000.0 << 120.0 << 880.0;
        QTest::newRow("cut off at the top") << 1000.0 << -30.0 << 1000.0;
        QTest::newRow("cut off at the bottom") << 1000.0 << 390.0 << 640.0;
        QTest::newRow("near the start") << 40.0 << 120.0 << 0.0;
        QTest::newRow("near the end") << 1960.0 << 0.0 << 1600.0;
    }
    void aKeptFileStaysWhereItWas()
    {
        QFETCH(qreal, rowTop);
        QFETCH(qreal, offset);
        QTEST(MediaPaneSettings::scrollToKeep(rowTop, 40, offset, 400, 2000), "scrolled");
    }

    void contentShorterThanTheViewDoesNotScroll()
    {
        QCOMPARE(MediaPaneSettings::scrollToKeep(80, 40, 0, 400, 120), 0.0);
        QCOMPARE(MediaPaneSettings::scrollToKeep(80, 40, 0, 0, 120), 80.0);   // the pane is hidden
    }
};

QTEST_GUILESS_MAIN(MediaPaneSettingsTest)
#include "tst_mediapanesettings.moc"
