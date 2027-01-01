import QtQuick
import Visualis.Ui

// Gives one text editor a right-click menu of its own (#571), such as one with more items. Put it over the editor, or
// over the box that the editor is in. A field without one has the menu that all fields share, from RightClick.
MenuTarget {
    id: target

    required property var editor
    property TextMenu menu: TextMenu { editor: target.editor }

    textFirst: false
    menuFor: at => {
        target.menu.aimAt(target.mapToItem(target.editor, at))
        return target.menu
    }
}
