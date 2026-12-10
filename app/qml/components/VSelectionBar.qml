import QtQuick

// The 2px accent bar at the left edge of a selected row in a sidebar list (#265). Put it in the
// row's background; it spans the row's height less 4px at each end.
Rectangle {
    objectName: "selectionBar"
    anchors.left: parent.left
    anchors.leftMargin: 2
    anchors.top: parent.top
    anchors.bottom: parent.bottom
    anchors.topMargin: 4
    anchors.bottomMargin: 4
    width: 2
    radius: Theme.radiusPill
    color: Theme.accent
}
