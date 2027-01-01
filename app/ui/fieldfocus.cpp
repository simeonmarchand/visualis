#include "fieldfocus.h"

#include "textfieldclicks.h"

#include <QCoreApplication>
#include <QFocusEvent>
#include <QQuickWindow>
#include <QtQml/qqml.h>

#include <utility>

QPointer<QQuickItem> FieldFocusHold::s_held;

FieldFocus::FieldFocus(QObject *field)
    : QObject(field)
    , m_field(qobject_cast<QQuickItem *>(field))
{
    if (!m_field)
        return;
    connect(m_field, &QQuickItem::activeFocusChanged, this, &FieldFocus::update);
    m_active = m_field->hasActiveFocus();
}

void FieldFocus::update()
{
    const bool active = m_field->hasActiveFocus() || FieldFocusHold::isHeld(m_field);
    if (active == m_active)
        return;
    m_active = active;
    emit activeChanged();
}

FieldFocusHold::~FieldFocusHold()
{
    s_held = nullptr;   // the engine is going, and its fields with it
}

void FieldFocusHold::hold(QQuickItem *item)
{
    QQuickItem *focused = item && item->window() ? item->window()->activeFocusItem() : nullptr;
    // One menu can open while another is still open. The first menu then has the focus, and the edit continues.
    if (!focused || !TextFieldClicks::isTextEditor(focused))
        return;
    if (focused != s_held) {
        release();
        s_held = focused;
        s_held->installEventFilter(this);
    }
}

void FieldFocusHold::release()
{
    const QPointer<QQuickItem> field = std::exchange(s_held, nullptr);
    const bool lost = std::exchange(m_lost, false);
    if (!field)
        return;
    field->removeEventFilter(this);
    if (field->hasActiveFocus() && !(field->isVisible() && field->isEnabled())) {
        // The field was hidden while the menu was open. Qt still gives the focus back to it, and the operator can't see
        // what they type there.
        field->setFocus(false);
    } else if (lost && !field->hasActiveFocus()) {
        QFocusEvent out(QEvent::FocusOut, m_reason);
        QCoreApplication::sendEvent(field, &out);
    }
    // The field can be destroyed as it saves.
    if (auto *focus = field ? qobject_cast<FieldFocus *>(qmlAttachedPropertiesObject<FieldFocus>(field, false)) : nullptr)
        focus->update();
}

bool FieldFocusHold::eventFilter(QObject *, QEvent *event)
{
    if (event->type() == QEvent::FocusIn)
        m_lost = false;
    if (event->type() != QEvent::FocusOut)
        return false;
    m_lost = true;
    m_reason = static_cast<QFocusEvent *>(event)->reason();
    return true;
}
