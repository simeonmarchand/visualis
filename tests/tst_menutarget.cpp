#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQuickItem>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>
#include <QtTest>

#include <memory>

#include "quickitems.h"

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

namespace {

// A shown window with three tiles on a background. Each tile is a MenuTarget, and so is the background behind
// them. The tiles share one menu. The window counts the left clicks that reach a tile or the background.
class Tiles
{
public:
    Tiles()
    {
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            import QtQuick.Controls
            import Visualis.Ui
            Window {
                id: win
                width: 800; height: 600; visible: true
                property int clicks: 0
                property int wheels: 0
                property string chosen: ""
                function append(name) { names.append({ name: name }) }
                function remove(index) { names.remove(index) }
                ListModel {
                    id: names
                    ListElement { name: "a" }
                    ListElement { name: "b" }
                    ListElement { name: "c" }
                }
                MouseArea { anchors.fill: parent; onClicked: win.clicks++; onWheel: win.wheels++ }
                MenuTarget {
                    objectName: "space"
                    anchors.fill: parent
                    key: "space"
                    menuFor: () => spaceMenu
                }
                Repeater {
                    model: names
                    Rectangle {
                        id: tile
                        required property string name
                        required property int index
                        objectName: "tile_" + name
                        x: 50 + index * 250; y: 50; width: 100; height: 100
                        property alias hovered: under.containsMouse
                        property alias dragging: under.drag.active
                        MouseArea {
                            id: under
                            anchors.fill: parent
                            hoverEnabled: true
                            drag.target: Item {}
                            onClicked: win.clicks++
                        }
                        MenuTarget {
                            objectName: "target_" + tile.name
                            anchors.fill: parent
                            key: "tile:" + tile.name
                            menuFor: () => {
                                if (tile.name === "c")
                                    return null
                                tileMenu.about = tile.name
                                return tileMenu
                            }
                        }
                    }
                }
                Item {
                    id: card   // has its own menu, as a card of the right rail does
                    objectName: "card"
                    x: 50; y: 300; width: 300; height: 60
                    MenuTarget { anchors.fill: parent; key: "card"; menuFor: () => cardMenu }
                    VMenu {
                        id: cardMenu
                        objectName: "cardMenu"
                        VMenuItem { objectName: "cardItem"; text: "Edit"; onTriggered: win.chosen = "edit" }
                        VMenuItem { text: "Choose"; onTriggered: win.chosen = "choose" }
                    }
                }
                VMenu {
                    id: spaceMenu
                    objectName: "spaceMenu"
                    VMenuItem { text: "Add"; onTriggered: win.chosen = "add" }
                }
                VMenu {
                    id: tileMenu
                    objectName: "tileMenu"
                    property string about: ""
                    VMenuItem { objectName: "first"; text: "First"; onTriggered: win.chosen = "first " + tileMenu.about }
                    VMenuItem { objectName: "second"; text: "Second"; onTriggered: win.chosen = "second " + tileMenu.about }
                    VMenuItem { objectName: "dimmed"; text: "Dimmed"; enabled: false; onTriggered: win.chosen = "dimmed" }
                    VMenu {
                        objectName: "subMenu"
                        title: "More"
                        VMenuItem { objectName: "subItem"; text: "Sub"; onTriggered: win.chosen = "sub " + tileMenu.about }
                    }
                }
            })",
                          QUrl("qrc:/tst_menutarget/tiles.qml"));
        root.reset(component.create());
        window = qobject_cast<QQuickWindow *>(root.get());
        if (!window || !QTest::qWaitForWindowExposed(window))
            qFatal("the tiles didn't load: %s", qPrintable(component.errorString()));
        tileMenu = root->findChild<QObject *>("tileMenu");
        spaceMenu = root->findChild<QObject *>("spaceMenu");
        subMenu = root->findChild<QObject *>("subMenu");
    }

    QQuickItem *item(const QString &name) const { return findItem(window->contentItem(), name); }
    QPoint at(const QString &tile) const { return centreOf(*item("tile_" + tile)); }
    bool marked(const QString &target) const
    {
        const QQuickItem *found = item(target);
        return found && found->property("marked").toBool();
    }
    static bool isOpen(const QObject *menu) { return menu->property("visible").toBool(); }
    QString about() const { return tileMenu->property("about").toString(); }
    QString chosen() const { return window->property("chosen").toString(); }
    int clicks() const { return window->property("clicks").toInt(); }

    void append(const QString &name) const { QMetaObject::invokeMethod(window, "append", Q_ARG(QVariant, name)); }

    void rightPress(QPoint at) const { QTest::mousePress(window, Qt::RightButton, {}, at); }
    void rightRelease(QPoint at) const { QTest::mouseRelease(window, Qt::RightButton, {}, at); }
    void rightClick(QPoint at) const { QTest::mouseClick(window, Qt::RightButton, {}, at); }

    QQmlApplicationEngine engine;
    std::unique_ptr<QObject> root;
    QQuickWindow *window = nullptr;
    QObject *tileMenu = nullptr;
    QObject *spaceMenu = nullptr;
    QObject *subMenu = nullptr;
};

} // namespace

// Tests the behavior that every right-click menu shares (#570). The tests for each view have a smoke test of
// its menus.
class MenuTargetTest : public QObject
{
    Q_OBJECT

private slots:
    // The menu opens at the pointer while the button is still down. Letting go chooses nothing, and the menu
    // stays open.
    void opensOnThePress()
    {
        Tiles t;
        const QPoint at = t.at("b");
        t.rightPress(at);
        QVERIFY(Tiles::isOpen(t.tileMenu));
        QCOMPARE(t.about(), "b");
        auto *popup = t.tileMenu->property("contentItem").value<QQuickItem *>()->parentItem();
        QCOMPARE(popup->mapToScene(QPointF()).toPoint(), at + QPoint(1, 1));

        t.rightRelease(at);
        QTest::qWait(50);   // nothing to wait for: show that it stays open
        QVERIFY(Tiles::isOpen(t.tileMenu));
        QCOMPARE(t.chosen(), QString());
    }

    void marksWhatTheMenuIsAbout()
    {
        Tiles t;
        QVERIFY(!t.marked("target_a"));
        t.rightClick(t.at("a"));
        QVERIFY(t.marked("target_a"));
        QVERIFY(!t.marked("target_b"));
        QVERIFY(!t.marked("space"));

        QTest::keyClick(t.window, Qt::Key_Escape);
        QTRY_VERIFY(!Tiles::isOpen(t.tileMenu));
        QVERIFY(!t.marked("target_a"));

        t.rightClick(t.at("a"));
        QTest::mouseClick(t.window, Qt::LeftButton, {}, centreOf(*t.item("first")));
        QTRY_COMPARE(t.chosen(), "first a");
        QTRY_VERIFY(!t.marked("target_a"));
    }

    // The list can drop the row while its menu is open. If the list rebuilds the row with the same key, it's marked again.
    void theMarkFollowsTheThingNotItsRow()
    {
        Tiles t;
        t.rightClick(t.at("b"));
        QVERIFY(t.marked("target_b"));
        QVERIFY(QMetaObject::invokeMethod(t.window, "remove", Q_ARG(QVariant, 1)));
        QTRY_VERIFY(!t.item("target_b"));
        QVERIFY(Tiles::isOpen(t.tileMenu));

        t.append("b");
        QTRY_VERIFY(t.marked("target_b"));
        QTest::keyClick(t.window, Qt::Key_Escape);
        QTRY_VERIFY(!Tiles::isOpen(t.tileMenu));
        QVERIFY(!t.marked("target_b"));
    }

    void aTargetWithNoMenuOpensNothing()
    {
        Tiles t;
        t.rightClick(t.at("c"));
        QVERIFY(!Tiles::isOpen(t.tileMenu));
        QVERIFY(!Tiles::isOpen(t.spaceMenu));
        QVERIFY(!t.marked("target_c"));
    }

    // One right-click closes the open menu and opens the menu of another target. This also works when both targets
    // use the same menu, and when a submenu is open.
    void aRightClickElsewhereOpensThatMenu()
    {
        Tiles t;
        t.rightClick(t.at("a"));
        t.rightClick(t.at("b"));
        QVERIFY(Tiles::isOpen(t.tileMenu));
        QCOMPARE(t.about(), "b");
        QVERIFY(t.marked("target_b"));
        QVERIFY(!t.marked("target_a"));

        QTest::mouseClick(t.window, Qt::LeftButton, {}, centreOf(*submenuItem(t.tileMenu, t.subMenu)));
        QTRY_VERIFY(t.subMenu->property("opened").toBool());
        t.rightClick(t.at("b"));   // where the menu opened
        QVERIFY(Tiles::isOpen(t.tileMenu) && !Tiles::isOpen(t.subMenu));
        QTest::mouseClick(t.window, Qt::LeftButton, {}, centreOf(*submenuItem(t.tileMenu, t.subMenu)));
        QTRY_VERIFY(t.subMenu->property("opened").toBool());
        t.rightClick(QPoint(700, 550));
        QVERIFY(!Tiles::isOpen(t.subMenu));
        QVERIFY(!Tiles::isOpen(t.tileMenu));
        QVERIFY(Tiles::isOpen(t.spaceMenu));
        QVERIFY(t.marked("space"));
        QVERIFY(!t.marked("target_b"));
        QCOMPARE(t.chosen(), QString());
    }

    void aRightClickInTheMenuDoesNothing()
    {
        Tiles t;
        t.rightClick(t.at("a"));
        t.rightClick(centreOf(*t.item("first")));
        QVERIFY(Tiles::isOpen(t.tileMenu));
        QVERIFY(!Tiles::isOpen(t.spaceMenu));
        QCOMPARE(t.about(), "a");
        QCOMPARE(t.chosen(), QString());
    }

    // A left click outside the menu only closes it. If a slide tile got the click, the slide would go live.
    void aLeftClickOutsideOnlyClosesTheMenu()
    {
        Tiles t;
        t.rightClick(t.at("a"));
        QTest::mouseClick(t.window, Qt::LeftButton, {}, t.at("b"));
        QTRY_VERIFY(!Tiles::isOpen(t.tileMenu));
        QVERIFY(!t.marked("target_a"));
        QCOMPARE(t.clicks(), 0);

        // The next click works as usual. It's away from the first, where a double-click guard could still block it.
        QTest::mouseClick(t.window, Qt::LeftButton, {}, t.at("a"));
        QCOMPARE(t.clicks(), 1);

        t.rightClick(t.at("a"));
        QTest::mouseClick(t.window, Qt::LeftButton, {}, centreOf(*submenuItem(t.tileMenu, t.subMenu)));
        QTRY_VERIFY(t.subMenu->property("opened").toBool());
        QTest::mouseClick(t.window, Qt::LeftButton, {}, t.at("c"));
        QTRY_VERIFY(!Tiles::isOpen(t.tileMenu) && !Tiles::isOpen(t.subMenu));
        QCOMPARE(t.clicks(), 1);
    }

    // As in Mac menus, the operator can press, drag to an item and let go. A small movement right after the press
    // doesn't count as a drag.
    void draggingToAnItemAndLettingGoChoosesIt()
    {
        Tiles t;
        const auto dragTo = [&](const QString &item) {
            t.window->setProperty("chosen", QString());
            t.rightPress(t.at("a"));
            const bool open = QTest::qWaitFor([&] { return t.tileMenu->property("opened").toBool(); });
            const QPoint over = centreOf(*t.item(item));
            QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() * 2);   // held, not a slip
            QTest::mouseMove(t.window, over - QPoint(0, 2));
            QTest::mouseMove(t.window, over);
            return open;
        };
        QVERIFY(dragTo("second"));
        QTRY_COMPARE(t.tileMenu->property("currentIndex").toInt(), 1);
        t.rightRelease(centreOf(*t.item("second")));
        QTRY_COMPARE(t.chosen(), "second a");
        QTRY_VERIFY(!Tiles::isOpen(t.tileMenu));

        QVERIFY(dragTo("dimmed"));
        t.rightRelease(centreOf(*t.item("dimmed")));
        QTest::qWait(50);   // nothing to wait for: show that it stays open
        QVERIFY(Tiles::isOpen(t.tileMenu));
        QCOMPARE(t.chosen(), QString());
        QTest::keyClick(t.window, Qt::Key_Escape);
        QTRY_VERIFY(!Tiles::isOpen(t.tileMenu));

        t.rightPress(t.at("a"));
        QTest::mouseMove(t.window, centreOf(*t.item("first")));
        t.rightRelease(centreOf(*t.item("first")));
        QTest::qWait(50);   // as above
        QVERIFY(Tiles::isOpen(t.tileMenu));
        QCOMPARE(t.chosen(), QString());
    }

    // In the window's corner the menu opens over the pointer. A long press there, without a drag, chooses nothing.
    void lettingGoWithoutADragChoosesNothing()
    {
        Tiles t;
        const QPoint corner(790, 590);
        t.rightPress(corner);
        QVERIFY(Tiles::isOpen(t.spaceMenu));
        auto *popup = t.spaceMenu->property("contentItem").value<QQuickItem *>()->parentItem();
        QVERIFY(popup->contains(popup->mapFromScene(corner)));
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() * 2);   // held, not a slip
        QTest::mouseMove(t.window, corner - QPoint(1, 1));   // a hand isn't perfectly still
        t.rightRelease(corner - QPoint(1, 1));
        QTest::qWait(50);   // nothing to wait for: show that it stays open
        QVERIFY(Tiles::isOpen(t.spaceMenu));
        QCOMPARE(t.chosen(), QString());
    }

    // What the menu is in can move while the menu is open, such as a card under one that grows. The menu stays where it
    // is, or a click could hit another item than the operator aimed at (#572).
    void anOpenMenuStaysWhenItsTargetMoves()
    {
        Tiles t;
        QQuickItem *card = t.item("card");
        t.rightClick(centreOf(*card));
        QTRY_VERIFY(t.root->findChild<QObject *>("cardMenu")->property("opened").toBool());
        const QPoint at = centreOf(*t.item("cardItem"));
        card->setY(card->y() + 34);
        QTest::qWait(50);   // nothing to wait for: show that it doesn't move
        QCOMPARE(centreOf(*t.item("cardItem")), at);
        QTest::mouseClick(t.window, Qt::LeftButton, {}, at);
        QTRY_COMPARE(t.chosen(), "edit");
    }

    // A list can move the row under a pointer that stays still, such as when a bar above it closes. That isn't a drag.
    void aTargetThatMovesIsNotADrag()
    {
        Tiles t;
        QQuickItem *tile = t.item("tile_a");
        tile->setPosition({690, 490});
        const QPoint corner(786, 586);
        t.rightPress(corner);
        QVERIFY(Tiles::isOpen(t.tileMenu));
        auto *popup = t.tileMenu->property("contentItem").value<QQuickItem *>()->parentItem();
        QVERIFY(popup->contains(popup->mapFromScene(corner)));
        QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() * 2);   // held, not a slip
        tile->setPosition({650, 450});
        QTest::mouseMove(t.window, corner - QPoint(1, 1));
        t.rightRelease(corner - QPoint(1, 1));
        QTest::qWait(50);   // nothing to wait for: show that it stays open
        QVERIFY(Tiles::isOpen(t.tileMenu));
        QCOMPARE(t.tileMenu->property("currentIndex").toInt(), -1);
        QCOMPARE(t.chosen(), QString());
    }

    void leavesOtherInputToWhatIsUnderIt()
    {
        Tiles t;
        QTest::mouseMove(t.window, t.at("a") - QPoint(3, 3));
        QTest::mouseMove(t.window, t.at("a"));
        QTRY_VERIFY(t.item("tile_a")->property("hovered").toBool());
        QTest::mouseClick(t.window, Qt::LeftButton, {}, t.at("a"));
        QCOMPARE(t.clicks(), 1);
        QTest::wheelEvent(t.window, t.at("a"), {0, -120});
        QTRY_COMPARE(t.window->property("wheels").toInt(), 1);

        QTest::mousePress(t.window, Qt::LeftButton, {}, t.at("b"));
        for (int step = 1; step <= 5; ++step)
            QTest::mouseMove(t.window, t.at("b") + QPoint(step * 8, 0));
        const bool dragged = t.item("tile_b")->property("dragging").toBool();
        t.rightPress(t.at("b") + QPoint(40, 0));   // a slip during the drag
        t.rightRelease(t.at("b") + QPoint(40, 0));
        QTest::mouseRelease(t.window, Qt::LeftButton, {}, t.at("b") + QPoint(40, 0));
        QVERIFY(dragged);
        QVERIFY(!Tiles::isOpen(t.tileMenu));
    }

    // The output keys do nothing while the menu is open, as with every menu (#283).
    void countsAsOpen()
    {
        Tiles t;
        auto *open = t.engine.singletonInstance<QObject *>("Visualis.Ui", "OpenDialogs");
        QVERIFY(open);
        t.rightClick(t.at("a"));
        QCOMPARE(open->property("count").toInt(), 1);
        t.rightClick(t.at("b"));
        QCOMPARE(open->property("count").toInt(), 1);
        QTest::keyClick(t.window, Qt::Key_Escape);
        QTRY_COMPARE(open->property("count").toInt(), 0);
    }
};

QTEST_MAIN(MenuTargetTest)
#include "tst_menutarget.moc"
