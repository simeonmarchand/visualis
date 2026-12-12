#pragma once

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

class QMouseEvent;
class QQuickWindow;

// The input side of SecondClickGuard (#464). It filters the mouse events of `item`'s window.
// While `open` is true, it notes each left press. Once `open` turns false, it eats a left press
// that Qt would count as the second click of a double-click with the last noted press, and the
// double-click, moves and release that follow it. It judges by the events' own timestamps, as Qt
// does, not by the clock: a busy GUI thread between the first click and the close, such as a
// grid rebuilt before the close, can't let the second click through.
class SecondClickFilter : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem *item READ item WRITE setItem NOTIFY itemChanged)
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY openChanged)

public:
    using QObject::QObject;
    ~SecondClickFilter() override;

    QQuickItem *item() const;
    void setItem(QQuickItem *item);
    bool open() const { return m_open; }
    void setOpen(bool open);

signals:
    void itemChanged();
    void openChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void watch(QQuickWindow *window);
    bool isSecondClick(const QMouseEvent &press) const;

    QPointer<QQuickItem> m_item;
    QPointer<QQuickWindow> m_window;
    bool m_open = false;
    bool m_pressed = false;   // a left press was noted while open
    QPointF m_pressAt;        // in the window
    quint64 m_pressTime = 0;
    bool m_armed = false;       // closed after a noted press, and no other press since
    bool m_swallowing = false;  // between an eaten press and its release
};
