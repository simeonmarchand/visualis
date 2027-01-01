import QtQuick
import Visualis.Ui

// Gives one text editor its own right-click menu (#571), such as one with more items. Put it over the editor, or over
// the box that the editor is in. A field without a TextMenuTarget has the menu that all fields share, from RightClick.
MenuTarget {
    id: target

    required property var editor
    required property TextMenu menu

    textFirst: false
    menuFor: at => {
        target.menu.aimAt(target.mapToItem(target.editor, at))
        return target.menu
    }
}
