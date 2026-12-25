pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A saved list in the right rail: the stage messages (#373), the stage timers (#372) or the props (#376). It has
// a StageRow for each item, a menu that edits, moves and deletes an item, and notes above and below.
// Nothing here takes the keyboard focus, so the live keys keep working after a click.
ColumnLayout {
    id: root
    spacing: Theme.xs

    required property SavedListModel model
    // The prefix of the object names here, such as "stageTimer".
    required property string itemName
    // The StageRow for one item. The model's roles set its required properties.
    property alias delegate: rows.delegate
    // Shown while the list is empty.
    property string emptyText: ""
    // Why the stage layout can't show the items, or "" when it can. This shows before an item is up,
    // so the operator finds out before the sermon.
    property string layoutProblem: ""
    // The dialog shows its own errors, so the report hides while the dialog is open.
    property bool dialogOpen: false

    signal editRequested(string id)

    // Deletes the item the menu opened for. A list that asks first replaces it.
    property var deleteItem: id => root.model.remove(id)

    function openMenu(id: string, row: int, at: Item) {
        rowMenu.itemId = id
        rowMenu.row = row
        rowMenu.popup(at)
    }

    component Note: Label {
        Layout.fillWidth: true
        color: Theme.warning
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }

    QtObject {
        // Acts by id on the item it opened for, because the rows can change while it's open.
        readonly property VMenu itemMenu: VMenu {
            id: rowMenu
            objectName: root.itemName + "Menu"
            property string itemId: ""
            property int row: 0

            VMenuItem {
                objectName: root.itemName + "Edit"
                text: "Edit…"
                onTriggered: root.editRequested(rowMenu.itemId)
            }
            VMenuItem {
                objectName: root.itemName + "Up"
                text: "Move Up"
                enabled: rowMenu.row > 0
                onTriggered: root.model.move(rowMenu.itemId, -1)
            }
            VMenuItem {
                objectName: root.itemName + "Down"
                text: "Move Down"
                enabled: rowMenu.row < root.model.count - 1
                onTriggered: root.model.move(rowMenu.itemId, 1)
            }
            VMenuSeparator {}
            VMenuItem {
                objectName: root.itemName + "Delete"
                text: "Delete"
                onTriggered: root.deleteItem(rowMenu.itemId)
            }
        }
    }

    Note {
        objectName: root.itemName + "sEmpty"
        visible: root.model.count === 0
        text: root.emptyText
        color: Theme.textTertiary
    }

    Note {
        objectName: root.itemName + "sNoBox"
        visible: root.model.count > 0 && root.layoutProblem !== ""
        text: root.layoutProblem
    }

    Repeater {
        id: rows
        model: root.model
    }

    // Why a move or a delete wasn't saved.
    Note {
        objectName: root.itemName + "sReport"
        visible: text !== "" && !root.dialogOpen
        text: root.model.report
    }
}
