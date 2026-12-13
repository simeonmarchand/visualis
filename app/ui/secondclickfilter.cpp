#include "secondclickfilter.h"

#include <QGuiApplication>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QStyleHints>

SecondClickFilter::~SecondClickFilter()
{
    setWindow(nullptr);
}

QQuickItem *SecondClickFilter::item() const
{
    return m_item;
}

void SecondClickFilter::setItem(QQuickItem *item)
{
    if (item == m_item)
        return;
    if (m_item)
        disconnect(m_item, &QQuickItem::windowChanged, this, &SecondClickFilter::setWindow);
    m_item = item;
    if (m_item)
        connect(m_item, &QQuickItem::windowChanged, this, &SecondClickFilter::setWindow);
    setWindow(m_item ? m_item->window() : nullptr);
    emit itemChanged();
}

void SecondClickFilter::setOpen(bool open)
{
    if (open == m_open)
        return;
    m_open = open;
    if (m_open) {
        // A press recorded the previous time the popup was open can't cause a block after the next close.
        m_pressed = m_armed = m_swallowing = false;
    } else {
        m_armed = m_pressed;
    }
    updateWatching();
    emit openChanged();
}

void SecondClickFilter::setWindow(QQuickWindow *window)
{
    if (window == m_window)
        return;
    if (m_window && m_watching)
        m_window->removeEventFilter(this);
    m_watching = false;
    m_window = window;
    updateWatching();
}

void SecondClickFilter::updateWatching()
{
    const bool watch = m_window && (m_open || m_armed || m_swallowing);
    if (watch == m_watching)
        return;
    m_watching = watch;
    if (watch)
        m_window->installEventFilter(this);
    else if (m_window)
        m_window->removeEventFilter(this);
}

// Qt counts a press as the second click of a double-click when it comes within the interval of
// the first press and within the distance of it on each axis.
bool SecondClickFilter::isSecondClick(const QMouseEvent &press) const
{
    const QStyleHints *hints = QGuiApplication::styleHints();
    const QPointF moved = press.scenePosition() - m_pressAt;
    return press.timestamp() >= m_pressTime
           && press.timestamp() - m_pressTime < quint64(hints->mouseDoubleClickInterval())
           && qAbs(moved.x()) <= hints->mouseDoubleClickDistance()
           && qAbs(moved.y()) <= hints->mouseDoubleClickDistance();
}

bool SecondClickFilter::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_window)
        return false;
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        const auto &press = static_cast<const QMouseEvent &>(*event);
        if (press.button() != Qt::LeftButton)
            return false;
        if (m_open) {
            m_pressed = true;
            m_pressAt = press.scenePosition();
            m_pressTime = press.timestamp();
            return false;
        }
        m_swallowing = m_armed && isSecondClick(press);
        m_armed = m_swallowing;   // a triple-click's third press is eaten too
        updateWatching();
        return m_swallowing;
    }
    case QEvent::MouseButtonDblClick:
        return m_swallowing;
    case QEvent::MouseMove:
        // The window can miss the release, such as when the operator switches apps with the
        // button down. A move without the button ends the swallow, so hover keeps working.
        if (!(static_cast<const QMouseEvent &>(*event).buttons() & Qt::LeftButton))
            m_swallowing = false;
        return m_swallowing;
    case QEvent::MouseButtonRelease:
        if (!m_swallowing || static_cast<const QMouseEvent &>(*event).button() != Qt::LeftButton)
            return false;
        m_swallowing = false;
        return true;
    default:
        return false;
    }
}
