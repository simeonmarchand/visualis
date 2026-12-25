pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The Box tab of Edit mode's Right Inspector (#179, #180), and Theme mode's box controls (#390).
// The box style panel has a six-way alignment bar, Position steppers for X and Y and Size steppers
// for width and height in reference pixels with an aspect-ratio lock (#400), a Rotation stepper and
// two flip buttons (#401), a region Opacity slider, and collapsible Fill, Stroke and Shadow sections
// (#400). A control is highlighted when it overrides the template.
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
    // Whether the size fields and the canvas drawn by the panel's owner keep the box's aspect ratio (#400).
    property bool aspectLocked: false
    // False when there is nothing to reset to, as for a template. When false, the panel hides Reset box.
    property bool resettable: true
    // False for a stage template, whose fill is always behind the whole box (#402).
    property bool lineFillOffered: true
    // Whether the box's text scrolls (#599). If it does, the fill is always behind the whole box.
    property bool scrolls: false

    signal alignRequested(string edge)
    signal edited(string path, var value)
    signal resetRequested(string path)
    signal resetBoxRequested()
    signal fillToggled()
    signal strokeToggled()
    signal shadowToggled()
    signal aspectLockToggled()
    // A size field's new width or height, as a fraction of the output. Qt.Horizontal means the width.
    signal resizeRequested(int orientation, real size)

    readonly property var frameObj: style && style.frame ? style.frame : ({ x: 0.06, y: 0.08, w: 0.88, h: 0.84 })
    readonly property bool anyFrameOverridden: BoxPlacement.properties.some(p => panel.overridden.includes(p))
    // The box's rotation, which decides how far past the edge the box may be (#401).
    readonly property real turn: style?.rotation ?? 0
    readonly property bool fillOverridden: panel.overridden.some(p => p.startsWith("fill."))
    readonly property bool strokeOverridden: panel.overridden.some(p => p.startsWith("boxStroke."))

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

    // Returns `fraction` of `ref` in whole pixels, rounded down.
    function floorPx(fraction: real, ref: int): int {
        return Math.max(0, Math.floor(fraction * ref + 1e-9))
    }

    // These return the range of the X or Y field for a box whose width or height is `size`, a fraction of
    // the output.
    function minPosition(size: real, ref: int): int {
        return -panel.floorPx(-BoxPlacement.minPosition(size, panel.turn), ref)
    }

    function maxPosition(size: real, ref: int): int {
        return panel.floorPx(BoxPlacement.maxPosition(size, panel.turn), ref)
    }

    // Returns an X or Y field's value as a fraction with 4 decimal places, kept in that range.
    function clampedFrac(px: real, ref: int, size: real): real {
        const low = -panel.floorPx(-BoxPlacement.minPosition(size, panel.turn), 10000) / 10000
        const high = panel.floorPx(BoxPlacement.maxPosition(size, panel.turn), 10000) / 10000
        return Math.max(low, Math.min(high, Math.round((px / ref) * 10000) / 10000))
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
            from: panel.minPosition(panel.frameObj.w ?? 0.05, panel.refWidth)
            to: panel.maxPosition(panel.frameObj.w ?? 0.05, panel.refWidth)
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
            from: panel.minPosition(panel.frameObj.h ?? 0.05, panel.refHeight)
            to: panel.maxPosition(panel.frameObj.h ?? 0.05, panel.refHeight)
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
            to: Math.max(Math.ceil(0.05 * panel.refWidth), panel.floorPx(BoxPlacement.largestSize(panel.frameObj.x ?? 0, panel.turn), panel.refWidth))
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
            to: Math.max(Math.ceil(0.05 * panel.refHeight), panel.floorPx(BoxPlacement.largestSize(panel.frameObj.y ?? 0, panel.turn), panel.refHeight))
            stepSize: 10
            suffix: " px"
            value: Math.round((panel.frameObj.h ?? 1) * panel.refHeight)
            onValueEdited: v => panel.resizeRequested(Qt.Vertical, v / panel.refHeight)
        }
    }

    // The box's rotation and flips (#401), like ProPresenter's Transform row.
    Label {
        text: "Transform"
        font: Theme.fontSection
        color: Theme.textSecondary
        Layout.topMargin: Theme.xs
    }

    VInspectorRow {
        Layout.fillWidth: true
        label: "Rotation"
        labelWidth: 56
        overridden: panel.isOverridden("rotation")
        mixed: panel.isMixed("rotation")
        resetObjectName: "reset_rotation"
        onResetRequested: panel.resetRequested("rotation")

        VStepper {
            objectName: "boxStepper_rotation"
            Layout.fillWidth: true
            from: -180
            to: 180
            suffix: "°"
            value: panel.style?.rotation ?? 0
            onValueEdited: v => panel.edited("rotation", v)
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.xs

        // Each button has its own reset. The label covers both buttons.
        VInspectorRow {
            Layout.fillWidth: false
            label: "Flip"
            labelWidth: 56
            overridden: panel.isOverridden("flipH") || panel.isOverridden("flipV")
            mixed: panel.isMixed("flipH") || panel.isMixed("flipV")
            showReset: panel.isOverridden("flipH")
            resetObjectName: "reset_flipH"
            onResetRequested: panel.resetRequested("flipH")

            VIconButton {
                objectName: "boxFlipH"
                iconName: "flip-horizontal"
                active: panel.style?.flipH ?? false
                focusPolicy: Qt.NoFocus
                tooltipText: "Flip horizontally"
                onClicked: panel.edited("flipH", !active)
            }
        }
        VInspectorRow {
            Layout.fillWidth: false
            labelWidth: 0
            showReset: panel.isOverridden("flipV")
            resetObjectName: "reset_flipV"
            onResetRequested: panel.resetRequested("flipV")

            VIconButton {
                objectName: "boxFlipV"
                iconName: "flip-vertical"
                active: panel.style?.flipV ?? false
                focusPolicy: Qt.NoFocus
                tooltipText: "Flip vertically"
                onClicked: panel.edited("flipV", !active)
            }
        }
        Item { Layout.fillWidth: true }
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

        // Whether the fill is behind the whole box or behind each line of text (#402).
        VInspectorRow {
            Layout.fillWidth: true
            visible: panel.lineFillOffered
            enabled: !panel.scrolls
            label: "Behind"
            labelWidth: 64
            overridden: panel.isOverridden("fill.lines")
            mixed: panel.isMixed("fill.lines")
            resetObjectName: "reset_fill.lines"
            onResetRequested: panel.resetRequested("fill.lines")

            VSegmentedControl {
                objectName: "fillLinesControl"
                opacity: panel.scrolls ? Theme.disabledOpacity : 1   // the bar doesn't dim itself
                Layout.fillWidth: true
                compact: true
                segmentFocusPolicy: Qt.NoFocus
                model: ["Box", "Lines"]
                currentIndex: panel.style.fill?.lines ? 1 : 0
                onActivated: index => panel.edited("fill.lines", index === 1)
            }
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

    // The box's stroke and shadow (#400), separate from the text's outline and shadow.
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

    ShadowSection {
        prefix: "boxShadow"
        colorTooltip: "Box shadow color"
        value: panel.style.boxShadow
        overridden: panel.overridden
        mixed: panel.mixed
        expanded: panel.shadowExpanded
        refHeight: panel.refHeight
        onToggled: panel.shadowToggled()
        onEdited: (path, value) => panel.edited(path, value)
        onResetRequested: path => panel.resetRequested(path)
        onColorRequested: (path, current) => panel.pickColor(path, current)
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
