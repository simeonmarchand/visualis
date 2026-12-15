pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The Box tab of Edit mode's Right Inspector (#179, #180), and Theme mode's box controls (#390):
// Quick 6-way alignment bar, reference-pixel Position (X/Y) & Size (W/H) steppers with an
// aspect-ratio lock (#400), region Opacity slider, and collapsible Fill, Stroke and Shadow
// controls (#400) with template-override highlights.
ColumnLayout {
    id: panel
    objectName: "boxStylePanel"
    spacing: Theme.sm

    property var style: ({})
    property var overridden: []
    property var mixed: []
    property int refWidth: 1920
    property int refHeight: 1080
    property bool fillExpanded: false
    property bool strokeExpanded: false
    property bool shadowExpanded: false
    // Whether the size fields, and the canvas the panel's owner draws, keep the box's shape (#400).
    property bool aspectLocked: false
    // False when there is nothing to reset to, as for a template. When false, the panel hides Reset box.
    property bool resettable: true

    signal alignRequested(string edge)
    signal edited(string path, var value)
    signal resetRequested(string path)
    signal resetBoxRequested()
    signal fillToggled()
    signal strokeToggled()
    signal shadowToggled()
    signal aspectLockToggled()
    // A size field's new width (Qt.Horizontal) or height, as a fraction of the output.
    signal resizeRequested(int orientation, real size)

    readonly property var frameObj: style && style.frame ? style.frame : ({ x: 0.06, y: 0.08, w: 0.88, h: 0.84 })
    readonly property bool anyFrameOverridden: ["frame.x", "frame.y", "frame.w", "frame.h"].some(p => panel.overridden.includes(p))
    readonly property bool fillOverridden: ["fill.enabled", "fill.color", "fill.opacity", "fill.radius", "fill.padding"].some(p => panel.overridden.includes(p))
    readonly property bool strokeOverridden: panel.overridden.some(p => p.startsWith("boxStroke."))
    readonly property bool shadowOverridden: panel.overridden.some(p => p.startsWith("boxShadow."))

    VColorDialog {
        id: colorDialog
        options: ColorDialog.ShowAlphaChannel
        property string path
        onAccepted: panel.edited(path, selectedColor.toString())
    }

    function pickColor(path: string, color: color) {
        colorDialog.path = path
        colorDialog.selectedColor = color
        colorDialog.open()
    }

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

    RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: Theme.xs

        Label {
            Layout.fillWidth: true
            text: "Size"
            font: Theme.fontSection
            color: Theme.textSecondary
        }
        VIconButton {
            objectName: "boxAspectLock"
            iconName: panel.aspectLocked ? "link" : "unlink"
            active: panel.aspectLocked
            compact: true
            focusPolicy: Qt.NoFocus
            tooltipText: panel.aspectLocked ? "Unlock aspect ratio" : "Lock aspect ratio"
            onClicked: panel.aspectLockToggled()
        }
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
            onValueEdited: v => panel.resizeRequested(Qt.Horizontal, v / panel.refWidth)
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
            onValueEdited: v => panel.resizeRequested(Qt.Vertical, v / panel.refHeight)
        }
    }

    // Region Opacity (0–100%).
    Label {
        text: "Appearance"
        font: Theme.fontSection
        color: Theme.textSecondary
        Layout.topMargin: Theme.xs
    }

    VInspectorRow {
        Layout.fillWidth: true
        label: "Opacity"
        labelWidth: 56
        overridden: panel.isOverridden("opacity")
        mixed: panel.isMixed("opacity")
        resetObjectName: "reset_opacity"
        onResetRequested: panel.resetRequested("opacity")

        VSlider {
            objectName: "boxOpacitySlider"
            Layout.fillWidth: true
            from: 0
            to: 1
            value: panel.style.opacity ?? 1.0
            onMoved: panel.edited("opacity", Math.round(value * 100) / 100)
        }
        Label {
            text: Math.round((panel.style.opacity ?? 1.0) * 100) + "%"
            font: Theme.fontMonoCaption
            color: Theme.textSecondary
            Layout.preferredWidth: 36
        }
    }

    // Collapsible Box Fill section (#180).
    CollapsibleHeader {
        objectName: "fillSectionHeader"
        title: "Fill"
        expanded: panel.fillExpanded
        hasOverride: panel.fillOverridden
        onToggled: panel.fillToggled()
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.xs
        visible: panel.fillExpanded
        spacing: Theme.xs

        VInspectorRow {
            Layout.fillWidth: true
            label: "Enabled"
            labelWidth: 64
            overridden: panel.isOverridden("fill.enabled")
            mixed: panel.isMixed("fill.enabled")
            resetObjectName: "reset_fill.enabled"
            onResetRequested: panel.resetRequested("fill.enabled")

            VCheckBox {
                objectName: "fillEnabledCheck"
                checked: panel.style.fill?.enabled ?? false
                onClicked: panel.edited("fill.enabled", checked)
            }
            Item { Layout.fillWidth: true }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Color"
            labelWidth: 64
            overridden: panel.isOverridden("fill.color")
            mixed: panel.isMixed("fill.color")
            resetObjectName: "reset_fill.color"
            onResetRequested: panel.resetRequested("fill.color")

            VColorSwatch {
                objectName: "fillColorSwatch"
                color: panel.style.fill?.color ?? "#000000"
                tooltipText: "Box fill color"
                onClicked: panel.pickColor("fill.color", color)
            }
            Label {
                Layout.fillWidth: true
                text: String(panel.style.fill?.color ?? "#000000").toUpperCase()
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Opacity"
            labelWidth: 64
            overridden: panel.isOverridden("fill.opacity")
            mixed: panel.isMixed("fill.opacity")
            resetObjectName: "reset_fill.opacity"
            onResetRequested: panel.resetRequested("fill.opacity")

            VSlider {
                objectName: "fillOpacitySlider"
                Layout.fillWidth: true
                from: 0
                to: 1
                value: panel.style.fill?.opacity ?? 0.6
                onMoved: panel.edited("fill.opacity", Math.round(value * 100) / 100)
            }
            Label {
                text: Math.round((panel.style.fill?.opacity ?? 0.6) * 100) + "%"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 36
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Radius"
            labelWidth: 64
            overridden: panel.isOverridden("fill.radius")
            mixed: panel.isMixed("fill.radius")
            resetObjectName: "reset_fill.radius"
            onResetRequested: panel.resetRequested("fill.radius")

            VSlider {
                objectName: "fillRadiusSlider"
                Layout.fillWidth: true
                from: 0
                to: 0.25
                value: panel.style.fill?.radius ?? 0
                onMoved: panel.edited("fill.radius", Math.round(value * 1000) / 1000)
            }
            Label {
                text: Math.round((panel.style.fill?.radius ?? 0) * panel.refHeight) + " px"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 42
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Padding"
            labelWidth: 64
            overridden: panel.isOverridden("fill.padding")
            mixed: panel.isMixed("fill.padding")
            resetObjectName: "reset_fill.padding"
            onResetRequested: panel.resetRequested("fill.padding")

            VSlider {
                objectName: "fillPaddingSlider"
                Layout.fillWidth: true
                from: 0
                to: 0.2
                value: panel.style.fill?.padding ?? 0
                onMoved: panel.edited("fill.padding", Math.round(value * 1000) / 1000)
            }
            Label {
                text: Math.round((panel.style.fill?.padding ?? 0) * panel.refHeight) + " px"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 42
            }
        }
    }

    // The box's own stroke and shadow (#400), apart from the text's outline and shadow.
    CollapsibleHeader {
        objectName: "strokeSectionHeader"
        title: "Stroke"
        expanded: panel.strokeExpanded
        hasOverride: panel.strokeOverridden
        onToggled: panel.strokeToggled()
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.xs
        visible: panel.strokeExpanded
        spacing: Theme.xs

        VInspectorRow {
            Layout.fillWidth: true
            label: "Enabled"
            labelWidth: 64
            overridden: panel.isOverridden("boxStroke.enabled")
            mixed: panel.isMixed("boxStroke.enabled")
            resetObjectName: "reset_boxStroke.enabled"
            onResetRequested: panel.resetRequested("boxStroke.enabled")

            VCheckBox {
                objectName: "strokeEnabledCheck"
                checked: panel.style.boxStroke?.enabled ?? false
                onClicked: panel.edited("boxStroke.enabled", checked)
            }
            Item { Layout.fillWidth: true }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Color"
            labelWidth: 64
            overridden: panel.isOverridden("boxStroke.color")
            mixed: panel.isMixed("boxStroke.color")
            resetObjectName: "reset_boxStroke.color"
            onResetRequested: panel.resetRequested("boxStroke.color")

            VColorSwatch {
                objectName: "strokeColorSwatch"
                color: panel.style.boxStroke?.color ?? "#ffffff"
                tooltipText: "Box stroke color"
                onClicked: panel.pickColor("boxStroke.color", color)
            }
            Label {
                Layout.fillWidth: true
                text: String(panel.style.boxStroke?.color ?? "#ffffff").toUpperCase()
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Width"
            labelWidth: 64
            overridden: panel.isOverridden("boxStroke.width")
            mixed: panel.isMixed("boxStroke.width")
            resetObjectName: "reset_boxStroke.width"
            onResetRequested: panel.resetRequested("boxStroke.width")

            VSlider {
                objectName: "strokeWidthSlider"
                Layout.fillWidth: true
                from: 0.001   // a pixel at 1080
                to: 0.05
                value: panel.style.boxStroke?.width ?? 0.002
                onMoved: panel.edited("boxStroke.width", Math.round(value * 10000) / 10000)
            }
            Label {
                text: Math.max(1, Math.round((panel.style.boxStroke?.width ?? 0.002) * panel.refHeight)) + " px"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 42
            }
        }
    }

    CollapsibleHeader {
        objectName: "boxShadowSectionHeader"
        title: "Shadow"
        expanded: panel.shadowExpanded
        hasOverride: panel.shadowOverridden
        onToggled: panel.shadowToggled()
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.xs
        visible: panel.shadowExpanded
        spacing: Theme.xs

        VInspectorRow {
            Layout.fillWidth: true
            label: "Enabled"
            labelWidth: 64
            overridden: panel.isOverridden("boxShadow.enabled")
            mixed: panel.isMixed("boxShadow.enabled")
            resetObjectName: "reset_boxShadow.enabled"
            onResetRequested: panel.resetRequested("boxShadow.enabled")

            VCheckBox {
                objectName: "boxShadowEnabledCheck"
                checked: panel.style.boxShadow?.enabled ?? false
                onClicked: panel.edited("boxShadow.enabled", checked)
            }
            Item { Layout.fillWidth: true }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Color"
            labelWidth: 64
            overridden: panel.isOverridden("boxShadow.color")
            mixed: panel.isMixed("boxShadow.color")
            resetObjectName: "reset_boxShadow.color"
            onResetRequested: panel.resetRequested("boxShadow.color")

            VColorSwatch {
                objectName: "boxShadowColorSwatch"
                color: panel.style.boxShadow?.color ?? "#000000"
                tooltipText: "Box shadow color"
                onClicked: panel.pickColor("boxShadow.color", color)
            }
            Label {
                Layout.fillWidth: true
                text: String(panel.style.boxShadow?.color ?? "#000000").toUpperCase()
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Opacity"
            labelWidth: 64
            overridden: panel.isOverridden("boxShadow.opacity")
            mixed: panel.isMixed("boxShadow.opacity")
            resetObjectName: "reset_boxShadow.opacity"
            onResetRequested: panel.resetRequested("boxShadow.opacity")

            VSlider {
                Layout.fillWidth: true
                from: 0
                to: 1
                value: panel.style.boxShadow?.opacity ?? 1
                onMoved: panel.edited("boxShadow.opacity", Math.round(value * 100) / 100)
            }
            Label {
                text: Math.round((panel.style.boxShadow?.opacity ?? 1) * 100) + "%"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 42
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Blur"
            labelWidth: 64
            overridden: panel.isOverridden("boxShadow.blur")
            mixed: panel.isMixed("boxShadow.blur")
            resetObjectName: "reset_boxShadow.blur"
            onResetRequested: panel.resetRequested("boxShadow.blur")

            VSlider {
                Layout.fillWidth: true
                from: 0
                to: 1
                value: panel.style.boxShadow?.blur ?? 0
                onMoved: panel.edited("boxShadow.blur", Math.round(value * 100) / 100)
            }
            Label {
                text: Math.round((panel.style.boxShadow?.blur ?? 0) * 100) + "%"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 42
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Offset"
            labelWidth: 64
            overridden: panel.isOverridden("boxShadow.offset")
            mixed: panel.isMixed("boxShadow.offset")
            resetObjectName: "reset_boxShadow.offset"
            onResetRequested: panel.resetRequested("boxShadow.offset")

            VSlider {
                Layout.fillWidth: true
                from: -0.05
                to: 0.05
                value: panel.style.boxShadow?.offset ?? 0
                onMoved: panel.edited("boxShadow.offset", Math.round(value * 10000) / 10000)
            }
            Label {
                text: Math.round((panel.style.boxShadow?.offset ?? 0) * panel.refHeight) + " px"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 42
            }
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
            visible: panel.resettable
            text: "Reset box"
            compact: true
            enabled: panel.anyFrameOverridden
            onClicked: panel.resetBoxRequested()
        }
    }
}
