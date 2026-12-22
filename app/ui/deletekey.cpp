#include "deletekey.h"

#include <QEvent>
#include <QQmlEngine>

namespace {

// Whether any part of `item` shows. It must be visible, not scrolled out of a clipping parent, and
// not outside the window.
bool isOnScreen(const QQuickItem &item)
{
    const QQuickWindow *window = item.window();
    if (!window || !window->isVisible() || !item.isVisible())
        return false;
    QRectF shown = item.mapRectToScene(item.boundingRect()) & QRectF({}, QSizeF(window->size()));
    for (const QQuickItem *parent = item.parentItem(); parent; parent = parent->parentItem()) {
        if (parent->clip())
            shown &= parent->mapRectToScene(parent->boundingRect());
    }
    // A ListView can leave less than a pixel of a scrolled-away row in view.
    return shown.width() >= 1 && shown.height() >= 1;
}

DeleteTarget *findTarget(QQuickItem *in, const QString &key)
{
    if (auto *target = qobject_cast<DeleteTarget *>(in);
        target && target->key() == key && target->isEnabled() && isOnScreen(*target))
        return target;
    const QList<QQuickItem *> children = in->childItems();
    for (QQuickItem *child : children) {
        if (DeleteTarget *found = findTarget(child, key))
            return found;
    }
    return nullptr;
}

} // namespace

void DeleteTarget::setKey(const QString &key)
{
    if (key == m_key)
        return;
    m_key = key;
    emit keyChanged();
    updatePicked();
}

void DeleteTarget::componentComplete()
{
    QQuickItem::componentComplete();
    if (QQmlEngine *engine = qmlEngine(this))
        m_deleteKey = engine->singletonInstance<DeleteKey *>("Visualis.Ui", "DeleteKey");
    if (m_deleteKey)
        connect(m_deleteKey, &DeleteKey::pickedChanged, this, &DeleteTarget::updatePicked);
    updatePicked();
}

void DeleteTarget::updatePicked()
{
    const bool picked = m_deleteKey && !m_key.isEmpty() && m_deleteKey->picked() == m_key;
    if (picked == m_picked)
        return;
    m_picked = picked;
    emit pickedChanged();
}

void DeleteKey::pick(DeleteTarget *target)
{
    pickKey(target ? target->key() : QString(), target);
}

void DeleteKey::pickKey(const QString &key, QQuickItem *in)
{
    if (!key.isEmpty() && in && in->window())
        set(key, in->window());
    else
        set({}, nullptr);
}

void DeleteKey::forget(const QString &kind)
{
    if (m_picked.startsWith(kind + QLatin1Char(':')))
        set({}, nullptr);
}

void DeleteKey::press()
{
    const QPointer<DeleteTarget> target = pickedTarget();
    set({}, nullptr);
    if (target)
        emit target->requested();
}

void DeleteKey::run(const QString &command)
{
    if (DeleteTarget *target = pickedTarget())
        emit target->commandRequested(command);
}

DeleteTarget *DeleteKey::pickedTarget() const
{
    return m_picked.isEmpty() || !m_window ? nullptr : findTarget(m_window->contentItem(), m_picked);
}

bool DeleteKey::eventFilter(QObject *watched, QEvent *event)
{
    // The window gets the press before its items do, so the last pick is already cleared when a row
    // picks itself on this click.
    if (watched == m_window && event->type() == QEvent::MouseButtonPress)
        set({}, nullptr);
    return false;
}

void DeleteKey::set(const QString &key, QQuickWindow *window)
{
    if (key == m_picked && window == m_window)
        return;
    if (window != m_window) {
        if (m_window)
            m_window->removeEventFilter(this);
        m_window = window;
        if (m_window)
            m_window->installEventFilter(this);
    }
    m_picked = key;
    emit pickedChanged();
}
