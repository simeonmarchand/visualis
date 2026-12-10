pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// Clickable color swatch trigger for inspector and template controls (spec §5).
AbstractButton {
    id: control

    property color color: Theme.textPrimary
    property string tooltipText: ""

    hoverEnabled: true
    implicitWidth: 32
    implicitHeight: 24
    padding: 3
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    contentItem: Rectangle {
        radius: Theme.radiusSm - 2
        color: control.color
        border.width: 1
        border.color: Theme.borderSubtle
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: control.down ? Theme.bgSurfacePressed : (control.hovered ? Theme.bgSurfaceHover : Theme.bgSurface)
        border.width: control.visualFocus ? 2 : 1
        border.color: control.visualFocus ? Theme.accent : (control.hovered ? Theme.borderStrong : Theme.borderDefault)

        Behavior on border.color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }
    }

    VTooltip {
        visible: control.hovered && control.tooltipText !== ""
        text: control.tooltipText
    }
}
