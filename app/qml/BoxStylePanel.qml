pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Edit mode Right Inspector -> Box tab (#179):
// Quick 6-way alignment bar + reference-pixel Position (X/Y) & Size (W/H) steppers with
// per-field template-override highlights and reset buttons.
ColumnLayout {
    id: panel
    objectName: "boxStylePanel"
    spacing: Theme.sm

    property var style: ({})
    property var overridden: []
    property var mixed: []
    property int refWidth: 1920
    property int refHeight: 1080

    signal alignRequested(string edge)
    signal edited(string path, var value)
    signal resetRequested(string path)
    signal resetBoxRequested()

    readonly property var frameObj: style && style.frame ? style.frame : ({ x: 0.06, y: 0.08, w: 0.88, h: 0.84 })
    readonly property bool anyFrameOverridden: ["frame.x", "frame.y", "frame.w", "frame.h"].some(p => panel.overridden.includes(p))

    function isOverridden(path: string): bool {
        return panel.overridden.includes(path)
    }

    function isMixed(path: string): bool {
        return panel.mixed.includes(path)
    }

    function maxPx(otherFrac: real, ref: int): int {
        return Math.max(0, Math.floor((1.0 - otherFrac) * ref + 1e-9))
    }

    function clampedFrac(px: real, ref: int, otherFrac: real): real {
        const limit = Math.max(0, Math.floor((1.0 - otherFrac) * 10000 + 1e-9) / 10000)
        return Math.min(limit, Math.round((px / ref) * 10000) / 10000)
    }

    Label {
        text: "Align"
        font: Theme.fontSection
        color: Theme.textSecondary
    }

    // 6-way quick alignment bar (H: Left/Center/Right | V: Top/Middle/Bottom).
    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 34
        radius: Theme.radiusMd
        color: Theme.bgWindow
        border.width: 1
        border.color: Theme.borderSubtle

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.xs
            anchors.rightMargin: Theme.xs
            spacing: 2

            VIconButton {
                objectName: "alignBox_left"
                Layout.fillWidth: true
                iconName: "align-left"
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: "Align left to safe area"
                onClicked: panel.alignRequested("left")
            }
            VIconButton {
                objectName: "alignBox_centerH"
                Layout.fillWidth: true
                iconName: "align-center"
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: "Center horizontally"
                onClicked: panel.alignRequested("centerH")
            }
            VIconButton {
                objectName: "alignBox_right"
                Layout.fillWidth: true
                iconName: "align-right"
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: "Align right to safe area"
                onClicked: panel.alignRequested("right")
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.preferredHeight: 18
                color: Theme.borderSubtle
            }

            VIconButton {
                objectName: "alignBox_top"
                Layout.fillWidth: true
                iconName: "align-top"
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: "Align top to safe area"
                onClicked: panel.alignRequested("top")
            }
            VIconButton {
                objectName: "alignBox_centerV"
                Layout.fillWidth: true
                iconName: "align-middle"
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: "Center vertically"
                onClicked: panel.alignRequested("centerV")
            }
            VIconButton {
                objectName: "alignBox_bottom"
                Layout.fillWidth: true
                iconName: "align-bottom"
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: "Align bottom to safe area"
                onClicked: panel.alignRequested("bottom")
            }
        }
    }

    Label {
        text: "Position"
        font: Theme.fontSection
        color: Theme.textSecondary
        Layout.topMargin: Theme.xs
    }

    VInspectorRow {
        Layout.fillWidth: true
        label: "X"
        labelWidth: 56
        overridden: panel.isOverridden("frame.x")
        mixed: panel.isMixed("frame.x")
        resetObjectName: "reset_frame.x"
        onResetRequested: panel.resetRequested("frame.x")

        VStepper {
            objectName: "boxStepper_x"
            Layout.fillWidth: true
            from: 0
            to: panel.maxPx(panel.frameObj.w ?? 0.05, panel.refWidth)
            stepSize: 10
            suffix: " px"
            value: Math.round((panel.frameObj.x ?? 0) * panel.refWidth)
            onValueEdited: v => panel.edited("frame.x", panel.clampedFrac(v, panel.refWidth, panel.frameObj.w ?? 0.05))
        }
    }

    VInspectorRow {
        Layout.fillWidth: true
        label: "Y"
        labelWidth: 56
        overridden: panel.isOverridden("frame.y")
        mixed: panel.isMixed("frame.y")
        resetObjectName: "reset_frame.y"
        onResetRequested: panel.resetRequested("frame.y")

        VStepper {
            objectName: "boxStepper_y"
            Layout.fillWidth: true
            from: 0
            to: panel.maxPx(panel.frameObj.h ?? 0.05, panel.refHeight)
            stepSize: 10
            suffix: " px"
            value: Math.round((panel.frameObj.y ?? 0) * panel.refHeight)
            onValueEdited: v => panel.edited("frame.y", panel.clampedFrac(v, panel.refHeight, panel.frameObj.h ?? 0.05))
        }
    }

    Label {
        text: "Size"
        font: Theme.fontSection
        color: Theme.textSecondary
        Layout.topMargin: Theme.xs
    }

    VInspectorRow {
        Layout.fillWidth: true
        label: "Width"
        labelWidth: 56
        overridden: panel.isOverridden("frame.w")
        mixed: panel.isMixed("frame.w")
        resetObjectName: "reset_frame.w"
        onResetRequested: panel.resetRequested("frame.w")

        VStepper {
            objectName: "boxStepper_w"
            Layout.fillWidth: true
            from: Math.ceil(0.05 * panel.refWidth)
            to: Math.max(Math.ceil(0.05 * panel.refWidth), panel.maxPx(panel.frameObj.x ?? 0, panel.refWidth))
            stepSize: 10
            suffix: " px"
            value: Math.round((panel.frameObj.w ?? 1) * panel.refWidth)
            onValueEdited: v => panel.edited("frame.w", panel.clampedFrac(v, panel.refWidth, panel.frameObj.x ?? 0))
        }
    }

    VInspectorRow {
        Layout.fillWidth: true
        label: "Height"
        labelWidth: 56
        overridden: panel.isOverridden("frame.h")
        mixed: panel.isMixed("frame.h")
        resetObjectName: "reset_frame.h"
        onResetRequested: panel.resetRequested("frame.h")

        VStepper {
            objectName: "boxStepper_h"
            Layout.fillWidth: true
            from: Math.ceil(0.05 * panel.refHeight)
            to: Math.max(Math.ceil(0.05 * panel.refHeight), panel.maxPx(panel.frameObj.y ?? 0, panel.refHeight))
            stepSize: 10
            suffix: " px"
            value: Math.round((panel.frameObj.h ?? 1) * panel.refHeight)
            onValueEdited: v => panel.edited("frame.h", panel.clampedFrac(v, panel.refHeight, panel.frameObj.y ?? 0))
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: Theme.sm

        Label {
            Layout.fillWidth: true
            text: "Reference: " + panel.refWidth + " × " + panel.refHeight
            font: Theme.fontMonoCaption
            color: Theme.textTertiary
        }

        VButton {
            objectName: "resetBoxFrame"
            text: "Reset box"
            compact: true
            enabled: panel.anyFrameOverridden
            onClicked: panel.resetBoxRequested()
        }
    }
}
