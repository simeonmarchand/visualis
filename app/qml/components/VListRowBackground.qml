import QtQuick

// The background of a row in a sidebar list (#265). It draws the selected, pressed, hovered or resting
// fill and one bar at the left edge. The bar is 3px `liveColor` while the row is live, otherwise 2px
// accent blue while the row is selected. Place and size it like any background, and the bar moves with it.
Rectangle {
    id: root

    property bool selected: false
    property bool hovered: false
    property bool down: false
    property bool live: false
    property color liveColor: Theme.live
    property color restColor: "transparent"

    radius: Theme.radiusSm
    color: selected ? Theme.accentMuted
         : (down ? Theme.bgSurfacePressed
         : (hovered ? Theme.bgSurfaceHover : restColor))

    Behavior on color {
        ColorAnimation {
            duration: Theme.durationFast
            easing.type: Theme.easingType
        }
    }

    Rectangle {
        objectName: "edgeBar"
        anchors.left: root.left
        anchors.leftMargin: 2
        anchors.top: root.top
        anchors.bottom: root.bottom
        anchors.topMargin: 4
        anchors.bottomMargin: 4
        width: root.live ? 3 : 2
        radius: Theme.radiusPill
        color: root.live ? root.liveColor : Theme.accent
        visible: root.live || root.selected
    }
}
