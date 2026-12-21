import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The header above an editor's Objects list. Edit mode uses it for slide objects, and Theme mode
// uses it for a template's boxes (#522). Buttons in `actions` go at its right end.
Rectangle {
    id: header

    property string title: "Objects"
    property alias actions: actionsRow.data

    implicitHeight: Math.max(26, actionsRow.implicitHeight)
    color: Theme.bgPanel

    Label {
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: Theme.sm + 2
        text: header.title
        font: Theme.fontSection
        color: Theme.textSecondary
    }
    Row {
        id: actionsRow
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: parent.right
        anchors.rightMargin: Theme.xs
    }
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.borderSubtle
    }
}
