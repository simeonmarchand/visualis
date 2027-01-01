#pragma once

#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

// Attached to a text field, `FieldFocus.active` says whether the operator is typing in it. It equals the field's
// activeFocus, except that it stays true while a right-click menu has the focus (#573). A field that saves, resets or
// closes when it loses the focus uses this instead of activeFocus, because a right-click alone must change nothing.
class FieldFocus : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("FieldFocus is attached to a text field")
    QML_ATTACHED(FieldFocus)
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    // This says whether the field gets the focus back when a menu closes and the operator chose nothing. A search field
    // turns this off, because the keys control the slides again once the operator moves on to something else.
    Q_PROPERTY(bool resumesAfterMenu MEMBER m_resumesAfterMenu NOTIFY resumesAfterMenuChanged)

public:
    explicit FieldFocus(QObject *field);
    static FieldFocus *qmlAttachedProperties(QObject *field) { return new FieldFocus(field); }

    bool active() const { return m_active; }
    void update();

signals:
    void activeChanged();
    void resumesAfterMenuChanged();

private:
    QQuickItem *const m_field;   // its owner
    bool m_active = false;
    bool m_resumesAfterMenu = true;
};

// Keeps the edit in a text field open while a right-click menu has the focus. The field isn't told that it lost the
// focus, so it sends no editingFinished and keeps its selection. RightClick has the only instance.
class FieldFocusHold : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    using QObject::QObject;
    ~FieldFocusHold() override;

    static bool isHeld(const QQuickItem *field) { return field && field == s_held; }

    // This is the field whose edit is kept open, or null.
    Q_INVOKABLE QQuickItem *field() const { return s_held; }
    // Call this just before a menu opens in the window of `item`. It does nothing if no text field there has the focus.
    Q_INVOKABLE void hold(QQuickItem *item);
    // Call this when the menu closes, and when the operator chooses an item that isn't about the field's text. If the
    // field doesn't have the focus then, this tells it that it lost the focus. The field then saves as it does on a left
    // click elsewhere.
    Q_INVOKABLE void release();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    static QPointer<QQuickItem> s_held;
    bool m_lost = false;   // the field lost the focus and hasn't heard it
    Qt::FocusReason m_reason = Qt::OtherFocusReason;
};
