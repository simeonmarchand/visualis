#pragma once

#include "quickitems.h"

#include <QDebug>
#include <QStringList>
#include <QVariantList>

#include <functional>
#include <utility>

// These are steps for the tests of right-click menus (#570 to #573).

// Right-clicks the point `at`. Returns "" if the menu named `menuName` under `scope` opened as soon as the button was
// down and stayed open, and `state` returned the same value before and after. `state` returns what the click must not
// change. `whileDown` can check more while the button is down. It returns what's wrong, or "" if nothing is.
[[nodiscard]] inline QString rightClickOpens(QQuickWindow *window, QPoint at, const QObject *scope, const QString &menuName,
                                             const std::function<QVariantList()> &state = [] { return QVariantList(); },
                                             const std::function<QString()> &whileDown = [] { return QString(); })
{
    const QVariantList before = state();
    QTest::mousePress(window, Qt::RightButton, {}, at);
    // The menu is looked up after the press, because the first right-click creates some menus.
    const auto *menu = scope->findChild<QObject *>(menuName);
    const bool onPress = menu && menu->property("visible").toBool();
    const QString wrong = whileDown();
    QTest::mouseRelease(window, Qt::RightButton, {}, at);
    if (!onPress)
        return menuName + QStringLiteral(" wasn't open when the button went down");
    if (!wrong.isEmpty())
        return wrong;
    if (!QTest::qWaitFor([menu] { return menu->property("opened").toBool(); }))
        return QStringLiteral("letting go closed it");
    if (const QVariantList after = state(); after != before)
        return QStringLiteral("it changed %1 to %2").arg(QDebug::toString(before), QDebug::toString(after));
    return {};
}

// Returns the open menu's entries, in order. A separator is "-", a checked item starts with "*", and a disabled item is
// in parentheses.
inline QStringList menuTexts(QObject *menu)
{
    QStringList texts;
    for (int i = 0; i < menu->property("count").toInt(); ++i) {
        QQuickItem *entry = nullptr;
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, i));
        if (!entry->isVisible() || entry->height() <= 0)
            continue;
        const QString text = entry->property("text").toString();
        texts << (text.isEmpty() ? QStringLiteral("-") : entry->property("chosen").toBool() ? u'*' + text
                  : entry->isEnabled() ? text : u'(' + text + u')');
    }
    return texts;
}

// Clicks the entry named `entry`. Returns whether the click closed the menu.
[[nodiscard]] inline bool chooseFromMenu(QQuickWindow *window, QObject *menu, const QString &entry)
{
    return clickCentre(window, popupItem(menu, entry))
           && QTest::qWaitFor([menu] { return !menu->property("visible").toBool(); });
}

// Returns the menu that is open in `window`, or null.
inline QObject *openMenu(const QQuickWindow *window)
{
    std::function<QObject *(const QQuickItem *)> find = [&find](const QQuickItem *item) -> QObject * {
        for (const QQuickItem *child : item->childItems()) {
            // The QObject parent of a menu's list is the menu.
            if (child->isVisible() && child->parent() && child->parent()->inherits("QQuickMenu")
                && child->parent()->property("visible").toBool())
                return child->parent();
            if (QObject *menu = find(child))
                return menu;
        }
        return nullptr;
    };
    return find(window->contentItem());
}

// Returns the text editors shown at or under `item`.
inline QList<QQuickItem *> textEditors(QQuickItem *item)
{
    QList<QQuickItem *> found;
    if (!item->isVisible())
        return found;
    if (item->inherits("QQuickTextInput") || item->inherits("QQuickTextEdit"))
        found << item;
    for (QQuickItem *child : item->childItems())
        found += textEditors(child);
    return found;
}

// Returns the marked targets in `item`, each as its key and its place in the window. While a list is still building a
// row, the row's mark is visible but its target isn't marked. Qt doesn't draw such a row.
inline QStringList marks(const QQuickItem *item)
{
    QStringList found;
    if (item->objectName() == QLatin1String("menuMark") && item->isVisible() && item->parentItem()->property("marked").toBool()) {
        const QPoint at = item->mapToScene(QPointF()).toPoint();
        found << QStringLiteral("%1 at %2,%3").arg(item->parentItem()->property("key").toString()).arg(at.x()).arg(at.y());
    }
    for (const QQuickItem *child : item->childItems())
        found << marks(child);
    return found;
}
inline QStringList marks(const QQuickWindow *window) { return marks(window->contentItem()); }

// Returns whether `item` is where it was at the last call. `last` stores that place.
inline bool settled(const QQuickItem *item, QPoint &last)
{
    const QPoint before = std::exchange(last, centreOf(*item));
    return !last.isNull() && last == before;
}
