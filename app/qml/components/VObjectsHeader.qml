import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The header over an editor's Objects list: Edit mode's slide objects and Theme mode's stage
// objects (#522).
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
