#include "operatorharness.h"

#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Show mode's whole service (#156): every item's slides under its header, run by clicks and
// keys, following what's live.
class ShowViewTest : public OperatorHarness
{
    Q_OBJECT

private slots:
    void initTestCase() { useTestKeychainEntry(); }
    void init() { QVERIFY(initHarness()); }
    void cleanup() { m_engine.reset(); }

    // The service whose item is on screen: the open one once its item goes live, still the
    // old one after another is opened, none when a library song replaces it.
    void theLiveServiceIsTheOneWhoseItemIsShowing()
    {
        const QStringList songs = makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        const QString sunday = m_services->openId();
        QVERIFY(m_services->addSong(songs[0]));
        QSignalSpy changed(m_services, &ServiceList::liveServiceChanged);
        QCOMPARE(m_services->liveServiceId(), QString());

        QVERIFY(m_live->goToItem(0));
        QCOMPARE(m_services->liveServiceId(), sunday);
        QCOMPARE(changed.size(), 1);
        QVERIFY(m_live->next());
        QCOMPARE(changed.size(), 1);   // the same service

        QVERIFY(m_services->createService("Evening"));
        QVERIFY(m_services->openId() != sunday);
        QCOMPARE(m_services->liveServiceId(), sunday);   // Sunday's song is still on screen

        QVERIFY(m_songs->goLive(0));
        QCOMPARE(m_services->liveServiceId(), QString());
        QCOMPARE(changed.size(), 2);
    }

    // Show shows the whole open service until the operator picks a library song, and again
    // once they pick an item or open a service.
    void aPickedLibrarySongIsShownUntilTheServiceIsPickedAgain()
    {
        makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(!m_services->showsLibrarySong());
        m_services->showLibrarySong();
        QVERIFY(m_services->showsLibrarySong());
        m_services->select(0);
        QVERIFY(!m_services->showsLibrarySong());
        m_services->showLibrarySong();
        QVERIFY(m_services->createService("Evening"));
        QVERIFY(!m_services->showsLibrarySong());
    }

    void songItemsNameTheirSong()
    {
        const QStringList songs = makeSongs({"Song 1"});
        QVERIFY(m_services->createService("Sunday"));
        QVERIFY(m_services->addSong(songs[0]));
        QVERIFY(m_services->addHeader(m_services->openId(), "Offering"));
        const QVariantList items = m_services->items();
        QCOMPARE(items[0].toMap().value("songId").toString(), songs[0]);
        QCOMPARE(items[1].toMap().value("songId").toString(), QString());
    }

    // A tile in another item takes that item live at that slide; one in the live item moves
    // within it.
    void clickingATileGoesLive()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 2));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 2);
        click(window, serviceTile(window, 1, 0));
        QCOMPARE(m_live->itemIndex(), 1);
        QCOMPARE(m_live->slideIndex(), 0);
        click(window, serviceTile(window, 4, 1));   // past the Offering header
        QCOMPARE(m_live->itemIndex(), 4);
        QCOMPARE(m_live->slideIndex(), 1);
    }

    // LIVE and NEXT mark the slides Next steps through, across items and past a header.
    void nextCrossesItemBoundaries()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 2));   // Song 2's last slide
        QTRY_VERIFY(serviceTile(window, 1, 2)->property("isCurrent").toBool());
        QVERIFY(serviceTile(window, 3, 0)->property("isNext").toBool());   // Song 3, past Offering
        QVERIFY(!serviceTile(window, 1, 0)->property("isNext").toBool());

        QTest::keyClick(window, Qt::Key_Space);
        QCOMPARE(m_live->itemIndex(), 3);
        QCOMPARE(m_live->slideIndex(), 0);
        QTRY_VERIFY(serviceTile(window, 3, 0)->property("isCurrent").toBool());
        QVERIFY(serviceTile(window, 3, 1)->property("isNext").toBool());
        QVERIFY(!serviceTile(window, 1, 2)->property("isCurrent").toBool());
    }

    void collapsingAHeaderHidesItsTiles()
    {
        QQuickWindow *window = serviceOperatorWindow();
        QVERIFY(serviceTile(window, 1, 0)->isVisible());
        click(window, item(window, "itemCollapse1"));
        QTRY_COMPARE(shownTiles(window, 1), 0);
        QCOMPARE(m_services->collapsed(), QStringList{m_services->items()[1].toMap().value("id").toString()});
        QCOMPARE(shownTiles(window, 0), 3);

        click(window, item(window, "itemCollapse1"));
        QTRY_COMPARE(shownTiles(window, 1), 3);
    }

private:
    // How many of item `itemIndex`'s tiles are on show (a recycled row's are hidden).
    static int shownTiles(QQuickWindow *window, int itemIndex)
    {
        const QString prefix = QStringLiteral("serviceTile%1_").arg(itemIndex);
        int shown = 0;
        forEachItem(window->contentItem(), [&](QQuickItem *i) {
            shown += i->objectName().startsWith(prefix) && i->isVisible();
        });
        return shown;
    }

    static void forEachItem(QQuickItem *root, const std::function<void(QQuickItem *)> &visit)
    {
        visit(root);
        for (QQuickItem *child : root->childItems())
            forEachItem(child, visit);
    }

    // Item `itemIndex`'s slide `slide` in the whole-service grid, scrolled into view.
    static QQuickItem *serviceTile(QQuickWindow *window, int itemIndex, int slide)
    {
        QMetaObject::invokeMethod(item(window, "serviceGrid"), "reveal", Q_ARG(int, itemIndex), Q_ARG(int, slide));
        return item(window, QStringLiteral("serviceTile%1_%2").arg(itemIndex).arg(slide));
    }
};

QTEST_MAIN(ShowViewTest)
#include "tst_showview.moc"
