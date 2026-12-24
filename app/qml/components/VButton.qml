pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Unified button primitive with primary, secondary, ghost, danger, and live variants (spec §5).
Button {
    id: control

    // "primary" | "secondary" | "ghost" | "danger" | "live". A live button puts something on screen.
    property string variant: "secondary"
    property string iconName: ""
    property real iconSize: compact ? 14 : 16
    property bool compact: false
    // Shows only the icon. `text` becomes the tooltip and is still the accessible name.
    property bool iconOnly: false
    // Marks a toggle that is on, as VIconButton's `active` does. The label stays textPrimary, which
    // is readable on the tint.
    property bool active: false

    readonly property bool isPrimary: variant === "primary"
    readonly property bool isGhost: variant === "ghost"
    readonly property bool isDanger: variant === "danger"
    readonly property bool isLive: variant === "live"
    readonly property bool isFilled: isPrimary || isDanger || isLive

    readonly property color fillColor: {
        // A disabled filled button draws as a plain control, because muted text is
        // unreadable on a colored fill.
        if (!control.enabled && isFilled)
            return Theme.bgSurface
        if (active)
            return control.down ? Theme.bgSurfacePressed : Theme.accentMuted
        if (isPrimary) {
            if (control.down)
                return Theme.accentPressed
            return control.hovered ? Theme.accentHover : Theme.accent
        }
        if (isDanger) {
            if (control.down)
                return Theme.dangerPressed
            return control.hovered ? Theme.dangerHover : Theme.danger
        }
        if (isLive) {
            // The same mixes as the hover and pressed fills in Theme.
            if (control.down)
                return Qt.tint(Theme.live, Qt.rgba(0, 0, 0, 0.15))
            return control.hovered ? Qt.tint(Theme.live, Qt.rgba(1, 1, 1, 0.15)) : Theme.live
        }
        if (isGhost) {
            if (control.down)
                return Theme.bgSurfacePressed
            return control.hovered ? Theme.bgSurfaceHover : "transparent"
        }
        if (control.down)
            return Theme.bgSurfacePressed
        return control.hovered ? Theme.bgSurfaceHover : Theme.bgSurface
    }

    readonly property color strokeColor: {
        if (control.visualFocus)
            return isFilled ? control.foregroundColor : Theme.accent
        if (active)
            return control.hovered ? Theme.accent : "transparent"
        if (isFilled)
            return control.enabled ? "transparent" : Theme.borderDefault
        if (isGhost)
            return control.hovered ? Theme.borderSubtle : "transparent"
        return control.hovered ? Theme.borderStrong : Theme.borderDefault
    }

    readonly property color foregroundColor: {
        if (!control.enabled)
            return Theme.textTertiary
        if (active)
            return Theme.textPrimary
        if (isPrimary || isDanger)
            return Theme.textOnAccent
        if (isLive)
            return Theme.textOn(control.fillColor)
        if (isGhost)
            return control.hovered || control.down ? Theme.textPrimary : Theme.textSecondary
        return Theme.textPrimary
    }

    hoverEnabled: true
    font: Theme.fontBodyMedium
    leftPadding: compact ? Theme.sm + 2 : Theme.md
    rightPadding: compact ? Theme.sm + 2 : Theme.md
    topPadding: 0
    bottomPadding: 0
    implicitHeight: compact ? 28 : 32
    implicitWidth: Math.max(implicitHeight, contentItem.implicitWidth + leftPadding + rightPadding)
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    contentItem: Item {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight

        RowLayout {
            id: row
            anchors.centerIn: parent
            anchors.verticalCenterOffset: control.down ? 0.5 : 0
            width: Math.min(implicitWidth, parent.width)
            spacing: Theme.xs + 2

            VIcon {
                visible: control.iconName !== ""
                name: control.iconName
                size: control.iconSize
                color: control.foregroundColor
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                objectName: "buttonLabel"
                visible: control.text !== "" && !control.iconOnly
                text: control.text
                font: control.font
                color: control.foregroundColor
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.alignment: Qt.AlignVCenter
            }
        }
    }

    Loader {
        active: control.iconOnly
        sourceComponent: VTooltip {
            objectName: "buttonTooltip"
            parent: control
            visible: control.hovered
            text: control.text
        }
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: control.fillColor
        border.width: control.visualFocus ? 2 : 1
        border.color: control.strokeColor

        Behavior on color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }

        // Subtle 1px top-edge highlight on elevated buttons (spec §3.1).
        Rectangle {
            visible: !control.isGhost && !control.down
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.leftMargin: 1
            anchors.rightMargin: 1
            anchors.topMargin: 1
            height: 1
            radius: Theme.radiusSm
            color: Theme.innerHighlight
        }
    }
}
