pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// One row of a StageList, for a saved message (#373) or timer (#372). The caller puts the row's
// content inside it. The row adds the badge for the item that's up and the "…" button. A right-click
// opens the same menu. The row never takes the keyboard focus, so the live keys keep working.
AbstractButton {
    id: row

    required property StageList list
    required property int index
    required property string itemId
    // Whether this item is up.
    property bool up: false
    // Why the stage doesn't show an item that's up, or "" when it does.
    property string problem: ""
    property string upText: "On stage"
    property string upTone: "next"
    default property alias content: slot.data

    objectName: list.itemName + index
    Layout.fillWidth: true
    implicitHeight: Math.max(32, contentItem.implicitHeight + topPadding + bottomPadding)
    leftPadding: Theme.sm + 2
    rightPadding: Theme.xs
    topPadding: Theme.xs
    bottomPadding: Theme.xs
    hoverEnabled: true
    focusPolicy: Qt.NoFocus

    contentItem: RowLayout {
        spacing: Theme.xs

        RowLayout {
            id: slot
            Layout.fillWidth: true
            spacing: Theme.xs
        }

        VBadge {
            objectName: row.list.itemName + "Up" + row.index
            visible: row.up
            text: row.problem === "" ? row.upText : "Not showing"
            tone: row.problem === "" ? row.upTone : "warning"
            showDot: true
        }

        VIconButton {
            objectName: row.list.itemName + "More" + row.index
            iconName: "more-horizontal"
            tooltipText: "Edit, move or delete"
            focusPolicy: Qt.NoFocus
            onClicked: row.list.openMenu(row.itemId, row.index, this)
        }
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: row.up ? Theme.nextMuted
             : row.down ? Theme.bgSurfacePressed : row.hovered ? Theme.bgSurfaceHover : Theme.bgPanel
        border.width: 1
        border.color: row.up ? Theme.next : row.hovered ? Theme.borderStrong : Theme.borderSubtle
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: row.list.openMenu(row.itemId, row.index, row)
    }
}
