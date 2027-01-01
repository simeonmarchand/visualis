#include "textfieldclicks.h"

#include <QCoreApplication>
#include <QMouseEvent>

TextFieldClicks::TextFieldClicks(QObject *parent)
    : QObject(parent)
{
    qApp->installEventFilter(this);
}

bool TextFieldClicks::isTextEditor(const QObject *object)
{
    return object->inherits("QQuickTextInput") || object->inherits("QQuickTextEdit");
}

void TextFieldClicks::acceptRightClicks(QQuickItem *editor)
{
    editor->setAcceptedMouseButtons(editor->acceptedMouseButtons() | Qt::RightButton);
}

QQuickItem *TextFieldClicks::editorAt(QQuickItem *item, QPointF at)
{
    if (!item->isVisible() || !item->isEnabled() || (item->clip() && !item->contains(at)))
        return nullptr;
    const QList<QQuickItem *> children = item->childItems();
    for (auto child = children.crbegin(); child != children.crend(); ++child) {
        if (QQuickItem *found = editorAt(*child, item->mapToItem(*child, at)))
            return found;
    }
    return isTextEditor(item) && item->contains(at) ? item : nullptr;
}

bool TextFieldClicks::eventFilter(QObject *watched, QEvent *event)
{
    // Every event in the app passes through here, so the cheap checks come first.
    const QEvent::Type type = event->type();
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease
        && type != QEvent::MouseButtonDblClick)
        return false;
    auto *mouse = static_cast<QMouseEvent *>(event);
    if (type == QEvent::MouseMove || type == QEvent::MouseButtonRelease) {
        if (!m_pressed || watched != m_pressed)
            return false;
        // The field can miss the release, for example if the operator switches apps with the button down.
        if (type == QEvent::MouseMove && !(mouse->buttons() & Qt::RightButton)) {
            m_pressed = nullptr;
            return false;
        }
        if (type == QEvent::MouseMove) {
            emit moved(mouse->scenePosition());
        } else if (mouse->button() == Qt::RightButton) {
            m_pressed = nullptr;
            emit released(mouse->scenePosition());
        }
        return true;
    }
    if (mouse->button() != Qt::RightButton)
        m_pressed = nullptr;
    auto *editor = qobject_cast<QQuickItem *>(watched);
    if (!editor || mouse->button() != Qt::RightButton || !isTextEditor(editor))
        return false;
    mouse->accept();
    // While the left button is down, the operator may be selecting text.
    if (type == QEvent::MouseButtonPress && mouse->buttons() == Qt::RightButton) {
        m_pressed = editor;
        emit pressed(editor, mouse->position());
    }
    return true;
}
