#pragma once

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

class QMouseEvent;
class QQuickWindow;

// The event filter behind SecondClickGuard (#464). It filters the mouse events of `item`'s window.
// While `open` is true, it records each left press. Once `open` turns false, it blocks a left press
// that Qt would count as the second click of a double-click with the last recorded press. It also
// blocks the double-click, move and release events that follow that press. It compares the events'
// own timestamps, as Qt does, not the current time. So a busy GUI thread between the first click
// and the close, such as a grid rebuilt before the close, can't let the second click through.
// The guard installs the filter on the window only while the popup is open or armed, so an idle
// guard filters no events.
// When `within` is set, a press outside `within` while the popup is open doesn't count. That press
// is a click on the item under a non-modal popup, so the double-click it starts belongs to that
// item (#493).
class SecondClickFilter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *item READ item WRITE setItem NOTIFY itemChanged)
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY openChanged)
    Q_PROPERTY(QQuickItem *within READ within WRITE setWithin NOTIFY withinChanged)

public:
    using QObject::QObject;
    ~SecondClickFilter() override;

    QQuickItem *item() const;
    void setItem(QQuickItem *item);
    bool open() const { return m_open; }
    void setOpen(bool open);
    QQuickItem *within() const;
    void setWithin(QQuickItem *within);

signals:
    void itemChanged();
    void openChanged();
    void withinChanged();
    // The operator pressed the right button while `open` is true (#570). Qt hasn't delivered the press yet, so if a
    // handler closes the popup, the item under it gets the press.
    void rightPressed(QPointF scenePosition);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void setWindow(QQuickWindow *window);
    void updateWatching();
    bool isSecondClick(const QMouseEvent &press) const;

    QPointer<QQuickItem> m_item;
    QPointer<QQuickWindow> m_window;
    QPointer<QQuickItem> m_within;
    bool m_watching = false;   // the filter is installed on m_window
    bool m_open = false;
    bool m_pressed = false;   // the last left press while open counted
    QPointF m_pressAt;        // in the window
    quint64 m_pressTime = 0;
    bool m_armed = false;       // closed after a recorded press, and no other press since
    bool m_swallowing = false;  // between a blocked press and its release
};
