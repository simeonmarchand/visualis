pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// Thin macOS-style overlay scrollbar that expands slightly on hover and fades when idle (spec §5).
ScrollBar {
    id: control

    readonly property bool expanded: control.hovered || control.pressed
    readonly property bool isVertical: control.orientation === Qt.Vertical

    policy: ScrollBar.AsNeeded
    hoverEnabled: true
    padding: 2
    implicitWidth: isVertical ? 10 : 0
    implicitHeight: isVertical ? 0 : 10

    contentItem: Item {
        implicitWidth: control.isVertical ? 6 : 28
        implicitHeight: control.isVertical ? 28 : 6

        Rectangle {
            objectName: "scrollThumb"
            anchors.centerIn: parent
            width: control.isVertical ? (control.expanded ? 6 : 4) : parent.width
            height: control.isVertical ? parent.height : (control.expanded ? 6 : 4)
            radius: Theme.radiusPill
            color: control.pressed || control.hovered ? Theme.borderStrong : Theme.borderDefault
            opacity: control.size < 1.0
                && (control.policy === ScrollBar.AlwaysOn || control.active || control.hovered || control.pressed)
                ? 1.0 : 0.0

            Behavior on opacity {
                NumberAnimation {
                    duration: Theme.durationNormal
                    easing.type: Theme.easing
                }
            }

            Behavior on width {
                enabled: control.isVertical
                NumberAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easing
                }
            }

            Behavior on height {
                enabled: !control.isVertical
                NumberAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easing
                }
            }
        }
    }

    background: Item {}
}
