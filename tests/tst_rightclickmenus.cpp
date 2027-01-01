#include "operatorharness.h"
#include "testbuild.h"
#include "library/showselection.h"
#include "live/stagemessages.h"

#include <QSettings>
#include <QtQml/qqmlextensionplugin.h>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

using namespace visualis;

// Each surface with a right-click menu opens its own menu through MenuTarget (#570). tst_menutarget tests the
// behavior the surfaces share.
class RightClickMenusTest : public OperatorHarness
{
    Q_OBJECT

private:
    // What the audience sees, as far as an operator's click can change it.
    QVariantList onScreen() const
    {
        return {m_live->itemId(), m_live->itemIndex(), m_live->slideIndex(), m_live->textCleared(),
                m_live->property("backgroundId"), m_live->property("backgroundCleared")};
    }

    // Presses the right button on `item` and lets go. Returns an empty string if the menu named `menu` was open
    // as soon as the button was down and stayed open, the target was marked, and nothing on screen changed.
    [[nodiscard]] QString opens(QQuickWindow *window, QQuickItem *item, const QString &menuName)
    {
        if (!item)
            return QStringLiteral("no such item");
        const QVariantList before = onScreen();
        const QPoint at = centreOf(*item);
        QTest::mousePress(window, Qt::RightButton, {}, at);
        auto *menu = window->findChild<QObject *>(menuName);
        const bool onPress = menu && menu->property("visible").toBool();
        const int marked = marks(window);
        QTest::mouseRelease(window, Qt::RightButton, {}, at);
        if (!onPress)
            return menuName + QStringLiteral(" wasn't open when the button went down");
        if (marked != 1)
            return QStringLiteral("%1 things were marked").arg(marked);
        if (!QTest::qWaitFor([menu] { return menu->property("opened").toBool(); }))
            return QStringLiteral("letting go closed it");
        if (onScreen() != before)
            return QStringLiteral("it changed what's on screen");
        return {};
    }

    static int marks(QQuickWindow *window)
    {
        int count = 0;
        forEachItem(window->contentItem(), [&](QQuickItem *i) {
            if (i->objectName() == QLatin1String("menuMark") && i->isVisible())
                ++count;
        });
        return count;
    }

    // Whether `item` is where it was at the last call, which `last` keeps.
    static bool settled(const QQuickItem *item, QPoint &last)
    {
        const QPoint before = std::exchange(last, centreOf(*item));
        return !last.isNull() && last == before;
    }

    static bool closeMenu(QQuickWindow *window, const QString &menuName)
    {
        QTest::keyClick(window, Qt::Key_Escape);
        auto *menu = window->findChild<QObject *>(menuName);
        return QTest::qWaitFor([&] { return !menu->property("visible").toBool() && marks(window) == 0; });
    }

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }
    void init()
    {
        QSettings().remove("show");
        QVERIFY(initHarness());
    }
    void cleanup() { m_engine.reset(); }

    void theSidebarAndTheRailOpenTheirMenus()
    {
        importImage("Sunrise");
        storeDeck("Announcements");
        auto *messages = m_engine->singletonInstance<StageMessages *>("Visualis.Ui", "StageMessages");
        QVERIFY(messages->add("Wrap up", 0));
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 0, 1));
        QCOMPARE(m_live->slideIndex(), 1);

        QCOMPARE(opens(window, item(window, "serviceItem1"), "itemMenu"), QString());
        QCOMPARE(m_services->selectedIndex(), 1);   // the Delete key acts on the item the menu is about
        QVERIFY(closeMenu(window, "itemMenu"));
        click(window, "drillBack");
        QCOMPARE(opens(window, item(window, "serviceRow0"), "serviceMenu"), QString());
        QVERIFY(closeMenu(window, "serviceMenu"));
        click(window, "songsTab");
        QCOMPARE(opens(window, item(window, "librarySong0"), "songRowMenu"), QString());
        QVERIFY(closeMenu(window, "songRowMenu"));
        click(window, "mediaTab");
        QCOMPARE(opens(window, item(window, "mediaTile0"), "mediaTileMenu"), QString());
        QVERIFY(closeMenu(window, "mediaTileMenu"));
        click(window, "mediaKindPresentations");
        QCOMPARE(opens(window, item(window, "presentationTile0"), "presentationTileMenu"), QString());
        QVERIFY(closeMenu(window, "presentationTileMenu"));
        window->resize(1500, 1800);   // tall enough to show the rail's messages
        QPoint placed;
        QTRY_VERIFY(settled(item(window, "stageMessage0"), placed) && placed.y() < window->height());
        QCOMPARE(opens(window, item(window, "stageMessage0"), "stageMessageMenu"), QString());
        QVERIFY(closeMenu(window, "stageMessageMenu"));
    }

    void aSlideInShowOpensItsMenuInEachView_data()
    {
        QTest::addColumn<QString>("viewButton");
        QTest::addColumn<QString>("name");
        QTest::newRow("grid") << "serviceViewGrid" << "serviceTile";
        QTest::newRow("list") << "serviceViewList" << "serviceListRow";
        QTest::newRow("text") << "serviceViewText" << "serviceTextRow";
    }
    void aSlideInShowOpensItsMenuInEachView()
    {
        QFETCH(QString, viewButton);
        QFETCH(QString, name);
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 0, 0));
        click(window, viewButton);
        QCOMPARE(opens(window, serviceTile(window, 0, 2, name), "showSlideMenu"), QString());
        QVERIFY(closeMenu(window, "showSlideMenu"));
    }

    // On one of several selected slides, the menu is about all of them, and they stay selected.
    void theMenuOfASelectionMarksAllOfIt()
    {
        QQuickWindow *window = serviceOperatorWindow();
        click(window, serviceTile(window, 1, 0));
        for (int slide = 0; slide < 3; ++slide)
            QTest::mouseClick(window, Qt::LeftButton, Qt::ControlModifier, centreOf(*serviceTile(window, 0, slide)));
        auto *selection = window->findChild<ShowSelection *>();
        QVERIFY(selection);
        const QVariantMap selected = selection->keysBySong();
        QCOMPARE(selection->count(), 3);
        const QVariantList before = onScreen();

        QTest::mousePress(window, Qt::RightButton, {}, centreOf(*serviceTile(window, 0, 1)));
        QVERIFY(window->findChild<QObject *>("showSlideMenu")->property("visible").toBool());
        QCOMPARE(marks(window), 3);
        QTest::mouseRelease(window, Qt::RightButton, {}, centreOf(*serviceTile(window, 0, 1)));
        QCOMPARE(selection->keysBySong(), selected);
        QCOMPARE(onScreen(), before);
        QVERIFY(closeMenu(window, "showSlideMenu"));
        QCOMPARE(selection->keysBySong(), selected);
    }

    void aSlideInEditsStripOpensItsMenu()
    {
        QVERIFY(m_songs->createFromPaste("Amazing Grace", "Verse 1\nFirst\n\nSecond\n\nChorus\nThird\n"));
        QQuickWindow *window = activeOperatorWindow();
        m_songs->goLive(0);
        QVERIFY(QMetaObject::invokeMethod(window, "editSong", Q_ARG(QString, m_songs->selectedId())));
        QQuickItem *tile = nullptr;
        QPoint placed;
        QTRY_VERIFY((tile = findItem(item(window, "slideStrip"), "previewTile1")) && tile->isVisible()
                    && settled(tile, placed) && placed.x() < 300);
        QCOMPARE(opens(window, tile, "slideContextMenu"), QString());
        QVERIFY(closeMenu(window, "slideContextMenu"));
    }
};

QTEST_MAIN(RightClickMenusTest)
#include "tst_rightclickmenus.moc"
