pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// Square toolbar and section header icon button with active toggle state and VTooltip (spec §5).
AbstractButton {
    id: control

    property string iconName: ""
    property real iconSize: 16
    property bool active: false
    property bool danger: false
    property bool compact: true
    property string tooltipText: ""
    property string shortcutText: ""
    // The icon's color when the button isn't hovered or pressed, for a button on a colored fill (#412).
    property color restIconColor: Theme.textSecondary
    // The hover fill for a button on a bar that already has the usual hover fill (#568).
    property color hoverFillColor: Theme.bgSurfaceHover

    readonly property bool isActive: active || checked

    readonly property color fillColor: {
        if (control.danger && control.isActive)
            return Theme.dangerMuted
        if (control.isActive)
            return Theme.accentMuted
        if (control.down)
            return Theme.bgSurfacePressed
        if (control.hovered)
            return control.hoverFillColor
        return "transparent"
    }

    readonly property color iconColor: {
        if (!control.enabled)
            return Theme.textTertiary
        if (control.danger && (control.isActive || control.hovered))
            return Theme.danger
        if (control.isActive)
            return Theme.accent
        return control.hovered || control.down ? Theme.textPrimary : control.restIconColor
    }

    hoverEnabled: true
    implicitWidth: compact ? 28 : 32
    implicitHeight: compact ? 28 : 32
    padding: 0
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    contentItem: Item {
        VIcon {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: control.down ? 0.5 : 0
            name: control.iconName
            size: control.iconSize
            color: control.iconColor
        }
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: control.fillColor
        border.width: control.visualFocus ? 2 : (control.danger && control.isActive ? 1 : 0)
        border.color: control.visualFocus ? Theme.accent : (control.danger && control.isActive ? Theme.danger : "transparent")

        Behavior on color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }
    }

    VTooltip {
        visible: control.hovered && control.tooltipText !== ""
        text: control.tooltipText
        shortcutText: control.shortcutText
    }
}
