pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// Edit mode Right Inspector -> Text style controls (#179):
// Copy/Paste Style clipboard, Font/Weight/Size (reference px), Color, Scaling (Shrink to Fit vs Fixed),
// Line Height, segmented H/V alignment bars, and collapsible Outline & Shadow sections.
ColumnLayout {
    id: panel
    objectName: "textStylePanel"
    spacing: Theme.sm

    property var style: ({})
    property var regions: []
    property string regionId: "main"
    property var overridden: []
    property var mixed: []
    property bool hasCopiedStyle: false
    property int refHeight: 1080

    readonly property bool dialogOpen: colorDialog.visible

    property bool outlineExpanded: false
    property bool shadowExpanded: false

    signal regionChosen(string id)
    signal edited(string path, var value)
    signal textSizeEdited(real maxSize, bool fixed)
    signal fixedScalingToggled(bool fixed)
    signal resetRequested(string path)
    signal copyStyleRequested()
    signal pasteStyleRequested()
    signal outlineToggled()
    signal shadowToggled()

    readonly property real maxSizeVal: style && style.maxSize !== undefined ? style.maxSize : 0.085
    readonly property real minSizeVal: style && style.minSize !== undefined ? style.minSize : 0.035
    readonly property bool isFixedScaling: Math.abs(maxSizeVal - minSizeVal) < 0.0005
    readonly property bool outlineOverridden: ["outline.color", "outline.width"].some(p => panel.overridden.includes(p))
    readonly property bool shadowOverridden: ["shadow.enabled", "shadow.color", "shadow.opacity", "shadow.blur", "shadow.offset"].some(p => panel.overridden.includes(p))

    function isOverridden(path: string): bool {
        return panel.overridden.includes(path)
    }

    function isMixed(path: string): bool {
        return panel.mixed.includes(path)
    }

    ColorDialog {
        id: colorDialog
        options: ColorDialog.ShowAlphaChannel
        property var apply: function (c) {}
        onAccepted: apply(selectedColor.toString())
    }

    component CollapsibleHeader: Rectangle {
        id: hdr
        required property string title
        required property bool expanded
        property bool hasOverride: false
        signal toggled()

        Layout.fillWidth: true
        Layout.topMargin: Theme.xs
        implicitHeight: 28
        radius: Theme.radiusSm
        color: hdrHover.hovered ? Theme.bgSurfaceHover : Theme.bgSurface

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.sm
            anchors.rightMargin: Theme.sm
            spacing: Theme.xs

            VIcon {
                name: hdr.expanded ? "chevron-down" : "chevron-right"
                size: 12
                color: Theme.textSecondary
            }
            Label {
                Layout.fillWidth: true
                text: hdr.title
                font: Theme.fontBodyMedium
                color: hdr.hasOverride ? Theme.cued : Theme.textPrimary
            }
            Rectangle {
                visible: hdr.hasOverride
                Layout.preferredWidth: 6
                Layout.preferredHeight: 6
                radius: Theme.radiusPill
                color: Theme.cued
            }
        }

        HoverHandler { id: hdrHover }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: hdr.toggled()
        }
    }

    // Copy Style / Paste Style clipboard buttons.
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.xs + 2

        VButton {
            objectName: "copyStyleButton"
            Layout.fillWidth: true
            text: "Copy Style"
            iconName: "copy"
            compact: true
            onClicked: panel.copyStyleRequested()
        }

        VButton {
            objectName: "pasteStyleButton"
            Layout.fillWidth: true
            text: "Paste Style"
            iconName: "layers"
            compact: true
            enabled: panel.hasCopiedStyle
            onClicked: panel.pasteStyleRequested()
        }
    }

    // Multi-region picker (shown only when the template defines > 1 region).
    ComboBox {
        Layout.fillWidth: true
        visible: panel.regions.length > 1
        model: panel.regions
        textRole: "name"
        valueRole: "id"
        currentIndex: indexOfValue(panel.regionId)
        onActivated: panel.regionChosen(currentValue)
    }

    // Font family
    VInspectorRow {
        Layout.fillWidth: true
        label: "Font"
        labelWidth: 74
        overridden: panel.isOverridden("fontFamily")
        mixed: panel.isMixed("fontFamily")
        resetObjectName: "reset_fontFamily"
        onResetRequested: panel.resetRequested("fontFamily")

        ComboBox {
            objectName: "fontFamily"
            Layout.fillWidth: true
            model: Qt.fontFamilies()
            currentIndex: model.indexOf(panel.style.fontFamily ?? "")
            displayText: panel.style.fontFamily ?? ""
            onActivated: panel.edited("fontFamily", currentText)
        }
    }

    // Weight
    VInspectorRow {
        Layout.fillWidth: true
        label: "Weight"
        labelWidth: 74
        overridden: panel.isOverridden("weight")
        mixed: panel.isMixed("weight")
        resetObjectName: "reset_weight"
        onResetRequested: panel.resetRequested("weight")

        ComboBox {
            objectName: "fontWeight"
            Layout.fillWidth: true
            textRole: "text"
            valueRole: "value"
            model: [
                { text: "Thin", value: 100 }, { text: "Extra Light", value: 200 }, { text: "Light", value: 300 },
                { text: "Regular", value: 400 }, { text: "Medium", value: 500 }, { text: "Semibold", value: 600 },
                { text: "Bold", value: 700 }, { text: "Extra Bold", value: 800 }, { text: "Black", value: 900 }
            ]
            currentIndex: indexOfValue(panel.style.weight ?? 400)
            displayText: currentIndex >= 0 ? currentText : String(panel.style.weight ?? "")
            onActivated: panel.edited("weight", currentValue)
        }
    }

    // Text Size (reference px at refHeight, mapped to maxSize).
    VInspectorRow {
        Layout.fillWidth: true
        label: "Size"
        labelWidth: 74
        overridden: panel.isOverridden("maxSize")
        mixed: panel.isMixed("maxSize")
        resetObjectName: "reset_maxSize"
        onResetRequested: panel.resetRequested("maxSize")

        VStepper {
            objectName: "textSizeStepper"
            Layout.fillWidth: true
            from: Math.ceil(0.01 * panel.refHeight)
            to: Math.floor(0.25 * panel.refHeight)
            stepSize: 2
            suffix: " px"
            value: Math.round(panel.maxSizeVal * panel.refHeight)
            onValueEdited: px => {
                const frac = Math.min(0.25, Math.max(0.01, Math.round((px / panel.refHeight) * 10000) / 10000))
                panel.textSizeEdited(frac, panel.isFixedScaling)
            }
        }
    }

    // Text Color (preserves objectName "reset_color" for tst_songeditor).
    VInspectorRow {
        Layout.fillWidth: true
        label: "Text Color"
        labelWidth: 74
        overridden: panel.isOverridden("color")
        mixed: panel.isMixed("color")
        resetObjectName: "reset_color"
        onResetRequested: panel.resetRequested("color")

        VColorSwatch {
            objectName: "textColorSwatch"
            color: panel.style.color ?? "#ffffff"
            tooltipText: "Text color"
            onClicked: {
                colorDialog.selectedColor = color
                colorDialog.apply = c => panel.edited("color", c)
                colorDialog.open()
            }
        }
        Label {
            Layout.fillWidth: true
            text: String(panel.style.color ?? "#ffffff").toUpperCase()
            font: Theme.fontMonoCaption
            color: Theme.textSecondary
        }
    }

    // Scaling (Shrink to Fit vs Fixed).
    VInspectorRow {
        Layout.fillWidth: true
        label: "Scaling"
        labelWidth: 74
        overridden: panel.isOverridden("minSize")
        mixed: panel.isMixed("minSize")
        resetObjectName: "reset_minSize"
        onResetRequested: panel.resetRequested("minSize")

        ComboBox {
            id: scalingChoice
            objectName: "textScalingChoice"
            Layout.fillWidth: true
            model: ["Shrink to Fit", "Fixed"]
            currentIndex: panel.isFixedScaling ? 1 : 0
            function resync() { currentIndex = Qt.binding(() => panel.isFixedScaling ? 1 : 0) }
            onActivated: idx => {
                panel.fixedScalingToggled(idx === 1)
                Qt.callLater(resync)
            }
        }
    }

    VInspectorRow {
        Layout.fillWidth: true
        visible: !panel.isFixedScaling
        label: "Min Size"
        labelWidth: 74
        overridden: panel.isOverridden("minSize")
        mixed: panel.isMixed("minSize")
        showReset: false

        VStepper {
            objectName: "textMinSizeStepper"
            Layout.fillWidth: true
            readonly property int minPx: Math.ceil(0.01 * panel.refHeight)
            from: minPx
            to: Math.max(minPx, Math.floor(panel.maxSizeVal * panel.refHeight + 1e-9))
            stepSize: 2
            suffix: " px"
            value: Math.round(panel.minSizeVal * panel.refHeight)
            onValueEdited: px => {
                const frac = Math.min(panel.maxSizeVal, Math.max(0.01, Math.round((px / panel.refHeight) * 10000) / 10000))
                panel.edited("minSize", frac)
            }
        }
    }

    // Line Height.
    VInspectorRow {
        Layout.fillWidth: true
        label: "Line Height"
        labelWidth: 74
        overridden: panel.isOverridden("lineHeight")
        mixed: panel.isMixed("lineHeight")
        resetObjectName: "reset_lineHeight"
        onResetRequested: panel.resetRequested("lineHeight")

        VStepper {
            objectName: "lineHeightStepper"
            Layout.fillWidth: true
            from: 0.6
            to: 2.5
            stepSize: 0.05
            decimals: 2
            suffix: "×"
            value: panel.style.lineHeight ?? 1.0
            onValueEdited: v => panel.edited("lineHeight", v)
        }
    }

    // Horizontal alignment segmented bar.
    VInspectorRow {
        Layout.fillWidth: true
        label: "Align"
        labelWidth: 74
        overridden: panel.isOverridden("align")
        mixed: panel.isMixed("align")
        resetObjectName: "reset_align"
        onResetRequested: panel.resetRequested("align")

        VSegmentedControl {
            objectName: "textHAlignControl"
            Layout.fillWidth: true
            compact: true
            segmentFocusPolicy: Qt.NoFocus
            model: [
                { icon: "align-left", value: "left", tooltip: "Align left" },
                { icon: "align-center", value: "center", tooltip: "Align center" },
                { icon: "align-right", value: "right", tooltip: "Align right" }
            ]
            currentIndex: Math.max(0, ["left", "center", "right"].indexOf(panel.style.align ?? "center"))
            onActivated: idx => panel.edited("align", ["left", "center", "right"][idx])
        }
    }

    // Vertical alignment segmented bar.
    VInspectorRow {
        Layout.fillWidth: true
        label: "Vertical"
        labelWidth: 74
        overridden: panel.isOverridden("verticalAlign")
        mixed: panel.isMixed("verticalAlign")
        resetObjectName: "reset_verticalAlign"
        onResetRequested: panel.resetRequested("verticalAlign")

        VSegmentedControl {
            objectName: "textVAlignControl"
            Layout.fillWidth: true
            compact: true
            segmentFocusPolicy: Qt.NoFocus
            model: [
                { icon: "align-top", value: "top", tooltip: "Align top" },
                { icon: "align-middle", value: "center", tooltip: "Align middle" },
                { icon: "align-bottom", value: "bottom", tooltip: "Align bottom" }
            ]
            currentIndex: Math.max(0, ["top", "center", "bottom"].indexOf(panel.style.verticalAlign ?? "center"))
            onActivated: idx => panel.edited("verticalAlign", ["top", "center", "bottom"][idx])
        }
    }

    // Collapsible Outline (Stroke) section.
    CollapsibleHeader {
        objectName: "outlineSectionHeader"
        title: "Outline"
        expanded: panel.outlineExpanded
        hasOverride: panel.outlineOverridden
        onToggled: panel.outlineToggled()
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.xs
        visible: panel.outlineExpanded
        spacing: Theme.xs

        VInspectorRow {
            Layout.fillWidth: true
            label: "Color"
            labelWidth: 68
            overridden: panel.isOverridden("outline.color")
            mixed: panel.isMixed("outline.color")
            resetObjectName: "reset_outline.color"
            onResetRequested: panel.resetRequested("outline.color")

            VColorSwatch {
                color: panel.style.outline?.color ?? "#000000"
                tooltipText: "Outline color"
                onClicked: {
                    colorDialog.selectedColor = color
                    colorDialog.apply = c => panel.edited("outline.color", c)
                    colorDialog.open()
                }
            }
            Item { Layout.fillWidth: true }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Width"
            labelWidth: 68
            overridden: panel.isOverridden("outline.width")
            mixed: panel.isMixed("outline.width")
            resetObjectName: "reset_outline.width"
            onResetRequested: panel.resetRequested("outline.width")

            Slider {
                Layout.fillWidth: true
                from: 0
                to: 0.01
                value: panel.style.outline?.width ?? 0
                onMoved: panel.edited("outline.width", value)
            }
            Label {
                text: ((panel.style.outline?.width ?? 0) * 100).toFixed(2) + "%"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 42
            }
        }
    }

    // Collapsible Shadow section.
    CollapsibleHeader {
        objectName: "shadowSectionHeader"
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
            labelWidth: 68
            overridden: panel.isOverridden("shadow.enabled")
            mixed: panel.isMixed("shadow.enabled")
            resetObjectName: "reset_shadow.enabled"
            onResetRequested: panel.resetRequested("shadow.enabled")

            CheckBox {
                checked: panel.style.shadow?.enabled ?? false
                onClicked: panel.edited("shadow.enabled", checked)
            }
            Item { Layout.fillWidth: true }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Color"
            labelWidth: 68
            overridden: panel.isOverridden("shadow.color")
            mixed: panel.isMixed("shadow.color")
            resetObjectName: "reset_shadow.color"
            onResetRequested: panel.resetRequested("shadow.color")

            VColorSwatch {
                color: panel.style.shadow?.color ?? "#000000"
                tooltipText: "Shadow color"
                onClicked: {
                    colorDialog.selectedColor = color
                    colorDialog.apply = c => panel.edited("shadow.color", c)
                    colorDialog.open()
                }
            }
            Item { Layout.fillWidth: true }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Opacity"
            labelWidth: 68
            overridden: panel.isOverridden("shadow.opacity")
            mixed: panel.isMixed("shadow.opacity")
            resetObjectName: "reset_shadow.opacity"
            onResetRequested: panel.resetRequested("shadow.opacity")

            Slider {
                Layout.fillWidth: true
                from: 0
                to: 1
                value: panel.style.shadow?.opacity ?? 0
                onMoved: panel.edited("shadow.opacity", value)
            }
            Label {
                text: Math.round((panel.style.shadow?.opacity ?? 0) * 100) + "%"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 36
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Blur"
            labelWidth: 68
            overridden: panel.isOverridden("shadow.blur")
            mixed: panel.isMixed("shadow.blur")
            resetObjectName: "reset_shadow.blur"
            onResetRequested: panel.resetRequested("shadow.blur")

            Slider {
                Layout.fillWidth: true
                from: 0
                to: 1
                value: panel.style.shadow?.blur ?? 0
                onMoved: panel.edited("shadow.blur", value)
            }
            Label {
                text: Math.round((panel.style.shadow?.blur ?? 0) * 100) + "%"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 36
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Offset"
            labelWidth: 68
            overridden: panel.isOverridden("shadow.offset")
            mixed: panel.isMixed("shadow.offset")
            resetObjectName: "reset_shadow.offset"
            onResetRequested: panel.resetRequested("shadow.offset")

            Slider {
                Layout.fillWidth: true
                from: -0.02
                to: 0.02
                value: panel.style.shadow?.offset ?? 0
                onMoved: panel.edited("shadow.offset", value)
            }
            Label {
                text: ((panel.style.shadow?.offset ?? 0) * 100).toFixed(2) + "%"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 44
            }
        }
    }
}
