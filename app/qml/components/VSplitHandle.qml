pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// 1px hairline split-pane divider with a 6px hit target, supporting both H and V splits (spec §5).
Item {
    id: root

    // 0 = auto-detect from geometry (SplitView stretches along the divider axis);
    // Qt.Horizontal = horizontal hairline (between top/bottom panes);
    // Qt.Vertical = vertical hairline (between left/right panes).
    property int orientation: 0

    readonly property bool isHorizontalDivider: orientation === Qt.Horizontal
        || (orientation === 0 && width > height)
    readonly property bool isHovered: SplitHandle.hovered || hoverHandler.hovered
    readonly property bool isPressed: SplitHandle.pressed

    implicitWidth: 6
    implicitHeight: 6

    HoverHandler {
        id: hoverHandler
        cursorShape: root.isHorizontalDivider ? Qt.SplitVCursor : Qt.SplitHCursor
    }

    Rectangle {
        anchors.centerIn: parent
        width: root.isHorizontalDivider ? parent.width : (root.isPressed ? 2 : 1)
        height: root.isHorizontalDivider ? (root.isPressed ? 2 : 1) : parent.height
        color: root.isPressed ? Theme.accent : (root.isHovered ? Theme.borderStrong : Theme.borderSubtle)

        Behavior on color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }
    }
}
