#pragma once

#include <QGuiApplication>
#include <QPoint>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QString>
#include <QStyleHints>
#include <QtGlobal>
#include <QtTest>

// Lookups in a Qt Quick item tree and a popup check, used by OperatorHarness and by the tests
// that don't use it.

// `item` or the first item under it named `name`. Delegates have no QObject parent, so this
// searches the visual item tree rather than using findChild.
inline QQuickItem *findItem(QQuickItem *item, const QString &name)
{
    if (item->objectName() == name)
        return item;
    for (QQuickItem *child : item->childItems()) {
        if (QQuickItem *found = findItem(child, name))
            return found;
    }
    return nullptr;
}

// Returns the output shape that each AudienceLyrics at or under `item` grows its text for (#402).
inline QList<double> outputAspects(const QQuickItem *item)
{
    QList<double> found;
    if (item->property("layerPrefix").isValid())
        found << item->property("outputAspect").toDouble();
    for (const QQuickItem *child : item->childItems())
        found += outputAspects(child);
    return found;
}

// Covers `window` with a MouseArea placed just under its popup overlay. The MouseArea counts the
// presses that reach it in its `presses` property. Tests use the count to show that nothing under
// a closing popup got the second click of a double-click (#493). The window owns the MouseArea.
// Aborts the run if the MouseArea can't be created.
inline QObject *coverWithPressCounter(QQuickWindow *window)
{
    QQuickItem *overlay = nullptr;
    for (QQuickItem *child : window->contentItem()->childItems()) {
        if (child->inherits("QQuickOverlay"))
            overlay = child;
    }
    QQmlEngine *engine = qmlEngine(window);
    if (!overlay || !engine)
        qFatal("the window has no popup overlay or no QML engine");
    QQmlComponent component(engine);
    component.setData("import QtQuick\nMouseArea { property int presses: 0; onPressed: presses++ }", QUrl());
    auto *counter = qobject_cast<QQuickItem *>(component.create());
    if (!counter)
        qFatal("couldn't make the press counter: %s", qPrintable(component.errorString()));
    counter->setParent(window->contentItem());
    counter->setParentItem(window->contentItem());
    counter->setSize(window->contentItem()->size());
    counter->setZ(overlay->z() - 1);
    return counter;
}

// Returns the combo boxes on screen under `root`. It searches the tree instead of using a fixed
// list, so a new combo box is included.
inline QList<QQuickItem *> visibleComboBoxes(QQuickItem *root)
{
    QList<QQuickItem *> found;
    if (root->isVisible() && root->inherits("QQuickComboBox"))
        found.append(root);
    for (QQuickItem *child : root->childItems())
        found += visibleComboBoxes(child);
    return found;
}

// Returns the item in `menu` that opens `submenu`, or null.
inline QQuickItem *submenuItem(QObject *menu, QObject *submenu)
{
    const int count = menu->property("count").toInt();
    for (int i = 0; i < count; ++i) {
        QQuickItem *item = nullptr;
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, i));
        if (item && item->property("subMenu").value<QObject *>() == submenu)
            return item;
    }
    return nullptr;
}

// Returns the item named `name` in the content of `popup`, such as a menu's list.
inline QQuickItem *popupItem(QObject *popup, const QString &name)
{
    auto *content = popup->property("contentItem").value<QQuickItem *>();
    return content ? findItem(content, name) : nullptr;
}

// Returns the entry named `name` from the menu named `menuName` or its submenus, or null if there is none. Several
// menus have an entry of the same name, such as an item's menu in the sidebar and in Show.
inline QObject *menuEntry(QQuickWindow *window, const QString &menuName, const QString &name)
{
    auto *menu = window->findChild<QObject *>(menuName);
    return menu ? menu->findChild<QObject *>(name) : nullptr;
}

// Returns `item`'s objectName, or its class name if it has none, to label a failure.
inline QString itemName(const QObject *item)
{
    return item->objectName().isEmpty() ? QString::fromLatin1(item->metaObject()->className()) : item->objectName();
}

// Opens `popup` in the operator window while the window is in `mode`. Checks that Main's app-wide
// keys are blocked while the popup is open. Cmd+1 must not change the mode, and Esc must close the
// popup (#457). Returns the failure message, or an empty string.
[[nodiscard]] inline QString popupHoldsModeKeys(QQuickWindow *window, QObject *popup, const QString &mode)
{
    if (!QMetaObject::invokeMethod(popup, "open"))
        return QStringLiteral("couldn't call open()");
    if (!QTest::qWaitFor([popup] { return popup->property("opened").toBool(); }))
        return QStringLiteral("it didn't open");
    QTest::keyClick(window, Qt::Key_1, Qt::ControlModifier);
    if (window->property("mode").toString() != mode)
        return QStringLiteral("Cmd+1 changed the mode");
    QTest::keyClick(window, Qt::Key_Escape);
    if (!QTest::qWaitFor([popup] { return !popup->property("visible").toBool(); }))
        return QStringLiteral("Esc didn't close it");
    return {};
}

// The delegate that `view`, a ListView or GridView, shows for row `index` once the view has
// placed it, else nullptr. Ask the view rather than search by name for anything whose position
// matters. The view builds rows past the visible area a step at a time, and a row still being
// built already has its name but sits at y 0 (#328). Aborts the run if the view can't be asked.
inline QQuickItem *placedItem(QQuickItem *view, int index)
{
    QQuickItem *found = nullptr;
    if (!QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, found), Q_ARG(int, index)))
        qFatal("%s has no itemAtIndex", qPrintable(view->objectName()));
    return found;
}

// Returns the centre of `item` in its window's coordinates.
inline QPoint centreOf(const QQuickItem &item)
{
    return item.mapToScene(QPointF(item.width() / 2, item.height() / 2)).toPoint();
}

// Clicks the centre of `item` in `window` with `button`. If `item` is null, clicks nothing and
// returns false.
[[nodiscard]] inline bool clickCentre(QQuickWindow *window, QQuickItem *item, Qt::MouseButton button = Qt::LeftButton)
{
    if (!item)
        return false;
    QTest::mouseClick(window, button, {}, centreOf(*item));
    return true;
}

// Sets the double-click interval until the returned guard goes out of scope.
[[nodiscard]] inline auto useDoubleClickInterval(int ms)
{
    QStyleHints *hints = QGuiApplication::styleHints();
    const int was = hints->mouseDoubleClickInterval();
    hints->setMouseDoubleClickInterval(ms);
    return qScopeGuard([hints, was] { hints->setMouseDoubleClickInterval(was); });
}
