pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// 1px hairline split-pane divider with a 6px hit target, supporting both H and V splits (spec §5).
Item {
    id: root

    // Matches SplitView.orientation semantics:
    // 0 = auto-detect from geometry (SplitView stretches along the divider axis);
    // Qt.Horizontal = horizontal SplitView (left/right panes -> vertical hairline);
    // Qt.Vertical = vertical SplitView (top/bottom panes -> horizontal hairline).
    property int splitOrientation: 0

    readonly property bool isHorizontalDivider: splitOrientation === Qt.Vertical
        || (splitOrientation === 0 && width > height)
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
