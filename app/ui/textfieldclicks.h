#pragma once

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

// Tells RightClick when the operator right-clicks a text field, so that every field has the text menu (#573) without an
// object or a line of its own. It filters the mouse events that Qt delivers to a TextField or a TextArea. Qt never
// shows its own text menu then, because the press is taken.
class TextFieldClicks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit TextFieldClicks(QObject *parent = nullptr);

    // Whether `object` is a text field or a text area, of Qt Quick Controls or a bare one.
    static bool isTextEditor(const QObject *object);
    // Qt delivers a right-click only to the text fields of Qt Quick Controls. A bare TextInput or TextEdit that wants the
    // menu calls this once.
    Q_INVOKABLE static void acceptRightClicks(QQuickItem *editor);
    // Returns the text field or area under a point of `item`, in `item` or its children, or null.
    Q_INVOKABLE static QQuickItem *editorAt(QQuickItem *item, QPointF at);

signals:
    // The right button went down over `editor`, moved and went up. The press is in the editor's coordinates and the
    // others are in the window's.
    void pressed(QQuickItem *editor, QPointF at);
    void moved(QPointF scenePosition);
    void released(QPointF scenePosition);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QPointer<QQuickItem> m_pressed;   // the editor that the button went down over
};
