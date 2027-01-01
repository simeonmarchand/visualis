#pragma once

#include <QObject>
#include <QPointF>
#include <QPointer>
#include <QQuickItem>
#include <QtQml/qqmlregistration.h>

// Tells RightClick when the operator right-clicks a text field. Every field then has the text menu (#573) without an
// object or a line of code of its own. This filters the mouse events that Qt delivers to a TextField or a TextArea. Qt
// then never shows its own text menu, because the filter takes the press.
class TextFieldClicks : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit TextFieldClicks(QObject *parent = nullptr);

    // Returns whether `object` is a text field or a text area, either from Qt Quick Controls or a bare one.
    static bool isTextEditor(const QObject *object);
    // Qt delivers a right-click only to the text fields of Qt Quick Controls. A bare TextInput or TextEdit that needs
    // the menu calls this once.
    Q_INVOKABLE static void acceptRightClicks(QQuickItem *editor);
    // Returns the text field or text area under a point of `item`, in `item` or its children, or null.
    Q_INVOKABLE static QQuickItem *editorAt(QQuickItem *item, QPointF at);

signals:
    // The operator pressed the right button over `editor`, moved the pointer and released the button. The press is in
    // the editor's coordinates, and the move and the release are in the window's.
    void pressed(QQuickItem *editor, QPointF at);
    void moved(QPointF scenePosition);
    void released(QPointF scenePosition);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QPointer<QQuickItem> m_pressed;   // the editor that the button went down over
};
