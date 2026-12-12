#pragma once

#include <QQuickItem>
#include <QQuickWindow>
#include <QString>
#include <QtGlobal>
#include <QtTest>

// Lookups in a Qt Quick item tree, and a check on popups, for OperatorHarness and the tests that
// don't use it.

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

// The combo boxes on screen under `root`, found rather than listed so a new one is included.
inline QList<QQuickItem *> visibleComboBoxes(QQuickItem *root)
{
    QList<QQuickItem *> found;
    if (root->isVisible() && root->inherits("QQuickComboBox"))
        found.append(root);
    for (QQuickItem *child : root->childItems())
        found += visibleComboBoxes(child);
    return found;
}

// `item`'s objectName, or its class name if it has none, to label a failure.
inline QString itemName(const QObject *item)
{
    return item->objectName().isEmpty() ? QString::fromLatin1(item->metaObject()->className()) : item->objectName();
}

// Opens `popup` in the operator window, which is in `mode`, and checks that the popup holds Main's
// app-wide keys: Cmd+1 leaves the mode alone, and Esc closes the popup (#457). Returns the
// failure message, or an empty string.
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
