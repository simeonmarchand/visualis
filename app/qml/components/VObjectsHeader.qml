import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The header above an editor's Objects list. Edit mode uses it for slide objects, and Theme mode
// uses it for stage objects (#522).
Rectangle {
    id: header

    property string title: "Objects"

    implicitHeight: 26
    color: Theme.bgPanel

    Label {
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: Theme.sm + 2
        text: header.title
        font: Theme.fontSection
        color: Theme.textSecondary
    }
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.borderSubtle
    }
}
