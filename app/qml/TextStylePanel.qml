pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The text style controls in Edit mode's Right Inspector (#179) and in Theme mode (#390):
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
    // False for a template that can't be edited: only Copy Style and the region picker work.
    property bool editable: true
    property int refHeight: 1080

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
    // This tolerance matches kFixedSizeTolerance in core/template/template.h, which the editors use.
    readonly property bool isFixedScaling: Math.abs(maxSizeVal - minSizeVal) < 0.0005
    readonly property bool isBold: (style && style.weight !== undefined ? style.weight : 400) >= 700
    readonly property bool isItalic: !!(style && style.italic)
    readonly property bool isUnderline: !!(style && style.underline)
    readonly property bool isStrikeout: !!(style && style.strikeout)
    readonly property bool formatOverridden: ["italic", "underline", "strikeout"].some(p => panel.overridden.includes(p))
    readonly property bool formatMixed: ["italic", "underline", "strikeout"].some(p => panel.mixed.includes(p))
    readonly property bool spacingOverridden: ["lineHeight", "letterSpacing"].some(p => panel.overridden.includes(p))
    readonly property bool outlineOverridden: ["outline.color", "outline.width"].some(p => panel.overridden.includes(p))
    readonly property bool shadowOverridden: ["shadow.enabled", "shadow.color", "shadow.opacity", "shadow.blur", "shadow.offset"].some(p => panel.overridden.includes(p))

    function isOverridden(path: string): bool {
        return panel.overridden.includes(path)
    }

    function isMixed(path: string): bool {
        return panel.mixed.includes(path)
    }

    VColorDialog {
        id: colorDialog
        objectName: "styleColorDialog"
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
                color: hdr.hasOverride ? Theme.warning : Theme.textPrimary
            }
            Rectangle {
                visible: hdr.hasOverride
                Layout.preferredWidth: 6
                Layout.preferredHeight: 6
                radius: Theme.radiusPill
                color: Theme.warning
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
            enabled: panel.editable && panel.hasCopiedStyle
            onClicked: panel.pasteStyleRequested()
        }
    }

    // Multi-region picker (shown only when the template defines > 1 region).
    VComboBox {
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
        enabled: panel.editable
        Layout.fillWidth: true
        label: "Font"
        labelWidth: 74
        overridden: panel.isOverridden("fontFamily")
        mixed: panel.isMixed("fontFamily")
        resetObjectName: "reset_fontFamily"
        onResetRequested: panel.resetRequested("fontFamily")

        VComboBox {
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
        enabled: panel.editable
        Layout.fillWidth: true
        label: "Weight"
        labelWidth: 74
        overridden: panel.isOverridden("weight")
        mixed: panel.isMixed("weight")
        resetObjectName: "reset_weight"
        onResetRequested: panel.resetRequested("weight")

        VComboBox {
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
        enabled: panel.editable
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

    // B / I / U / S format toggles + compact typography settings popover (Line Height & Letter Spacing).
    VInspectorRow {
        enabled: panel.editable
        Layout.fillWidth: true
        label: "Style"
        labelWidth: 74
        overridden: panel.formatOverridden
        mixed: panel.formatMixed
        resetObjectName: "reset_format"
        resetTooltip: "Reset italic, underline & strikeout"
        onResetRequested: {
            if (panel.isOverridden("italic"))
                panel.resetRequested("italic")
            if (panel.isOverridden("underline"))
                panel.resetRequested("underline")
            if (panel.isOverridden("strikeout"))
                panel.resetRequested("strikeout")
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 4

            VButton {
                objectName: "formatBoldButton"
                Layout.fillWidth: true
                text: "B"
                compact: true
                focusPolicy: Qt.NoFocus
                variant: panel.isBold ? "primary" : "default"
                onClicked: panel.edited("weight", panel.isBold ? 400 : 700)
            }
            VButton {
                objectName: "formatItalicButton"
                Layout.fillWidth: true
                text: "I"
                compact: true
                focusPolicy: Qt.NoFocus
                variant: panel.isItalic ? "primary" : "default"
                onClicked: panel.edited("italic", !panel.isItalic)
            }
            VButton {
                objectName: "formatUnderlineButton"
                Layout.fillWidth: true
                text: "U"
                compact: true
                focusPolicy: Qt.NoFocus
                variant: panel.isUnderline ? "primary" : "default"
                onClicked: panel.edited("underline", !panel.isUnderline)
            }
            VButton {
                objectName: "formatStrikeoutButton"
                Layout.fillWidth: true
                text: "S"
                compact: true
                focusPolicy: Qt.NoFocus
                variant: panel.isStrikeout ? "primary" : "default"
                onClicked: panel.edited("strikeout", !panel.isStrikeout)
            }
            VIconButton {
                id: typographySettingsBtn
                objectName: "typographySettingsButton"
                iconName: "sliders"
                compact: true
                focusPolicy: Qt.NoFocus
                active: typographySettingsPopup.opened || panel.spacingOverridden
                tooltipText: "Line height & letter spacing"
                onClicked: typographySettingsPopup.opened ? typographySettingsPopup.close() : typographySettingsPopup.open()

                Popup {
                    id: typographySettingsPopup
                    objectName: "typographySettingsPopup"
                    focus: true
                    x: Math.round(typographySettingsBtn.width - width)
                    y: typographySettingsBtn.height + 4
                    width: 248
                    padding: Theme.sm + 2
                    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

                    background: Rectangle {
                        radius: Theme.radiusMd
                        color: Theme.bgElevated
                        border.width: 1
                        border.color: Theme.borderDefault
                    }

                    contentItem: ColumnLayout {
                        spacing: Theme.sm

                        Label {
                            text: "Typography"
                            font: Theme.fontSection
                            color: Theme.textSecondary
                        }

                        VInspectorRow {
                            Layout.fillWidth: true
                            label: "Line Height"
                            labelWidth: 82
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

                        VInspectorRow {
                            Layout.fillWidth: true
                            label: "Spacing"
                            labelWidth: 82
                            overridden: panel.isOverridden("letterSpacing")
                            mixed: panel.isMixed("letterSpacing")
                            resetObjectName: "reset_letterSpacing"
                            onResetRequested: panel.resetRequested("letterSpacing")

                            VStepper {
                                objectName: "letterSpacingStepper"
                                Layout.fillWidth: true
                                from: -0.2
                                to: 0.5
                                stepSize: 0.02
                                decimals: 2
                                suffix: " em"
                                value: panel.style.letterSpacing ?? 0.0
                                onValueEdited: v => panel.edited("letterSpacing", Math.round(v * 1000) / 1000)
                            }
                        }
                    }
                }
            }
        }
    }

    // Capitalization (None, All Caps, Title Case).
    VInspectorRow {
        enabled: panel.editable
        Layout.fillWidth: true
        label: "Case"
        labelWidth: 74
        overridden: panel.isOverridden("capitalization")
        mixed: panel.isMixed("capitalization")
        resetObjectName: "reset_capitalization"
        onResetRequested: panel.resetRequested("capitalization")

        VComboBox {
            objectName: "capitalizationChoice"
            Layout.fillWidth: true
            textRole: "text"
            valueRole: "value"
            model: [
                { text: "None", value: "none" },
                { text: "All Caps", value: "all_caps" },
                { text: "Title Case", value: "title_case" }
            ]
            currentIndex: Math.max(0, indexOfValue(panel.style.capitalization ?? "none"))
            onActivated: panel.edited("capitalization", currentValue)
        }
    }

    // Text Color (preserves objectName "reset_color" for tst_songeditor).
    VInspectorRow {
        enabled: panel.editable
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
        enabled: panel.editable
        Layout.fillWidth: true
        label: "Scaling"
        labelWidth: 74
        overridden: panel.isOverridden("minSize")
        mixed: panel.isMixed("minSize")
        resetObjectName: "reset_minSize"
        onResetRequested: panel.resetRequested("minSize")

        VComboBox {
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
        enabled: panel.editable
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

    // Horizontal alignment segmented bar (Left | Center | Right | Justify).
    VInspectorRow {
        enabled: panel.editable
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
                { icon: "align-right", value: "right", tooltip: "Align right" },
                { icon: "align-justify", value: "justify", tooltip: "Justify" }
            ]
            currentIndex: Math.max(0, ["left", "center", "right", "justify"].indexOf(panel.style.align ?? "center"))
            onActivated: idx => panel.edited("align", ["left", "center", "right", "justify"][idx])
        }
    }

    // Vertical alignment segmented bar.
    VInspectorRow {
        enabled: panel.editable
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
        enabled: panel.editable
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

            VSlider {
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
        enabled: panel.editable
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

            VCheckBox {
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

            VSlider {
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

            VSlider {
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

            VSlider {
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
