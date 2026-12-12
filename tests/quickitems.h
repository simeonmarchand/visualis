#pragma once

#include <QGuiApplication>
#include <QPoint>
#include <QQuickItem>
#include <QScopeGuard>
#include <QString>
#include <QStyleHints>
#include <QtGlobal>

// Lookups in a Qt Quick item tree, for OperatorHarness and the tests that don't use it.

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

// Sets the double-click interval until the returned guard goes out of scope.
[[nodiscard]] inline auto useDoubleClickInterval(int ms)
{
    QStyleHints *hints = QGuiApplication::styleHints();
    const int was = hints->mouseDoubleClickInterval();
    hints->setMouseDoubleClickInterval(ms);
    return qScopeGuard([hints, was] { hints->setMouseDoubleClickInterval(was); });
}
