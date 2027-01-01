import QtQuick
import Visualis.Ui

// Marks what the open right-click menu is for. The mark is an accent line with a light line inside it. The selected
// look has only the accent line. The light line is also visible on a colored header and on a picture.
Rectangle {
    id: mark

    objectName: "menuMark"
    radius: Theme.radiusSm
    color: "transparent"
    border.width: 2
    border.color: Theme.accent

    Rectangle {
        anchors.fill: parent
        anchors.margins: 2
        radius: Math.max(0, mark.radius - 2)
        color: "transparent"
        border.width: 1
        border.color: Theme.textPrimary
    }
}
