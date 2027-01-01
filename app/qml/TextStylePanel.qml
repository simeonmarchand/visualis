pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The text style controls in Edit mode's Right Inspector (#179) and in Theme mode (#390):
// Copy/Paste Style clipboard, Font/Weight/Size (reference px), Color, Scaling (Shrink to Fit, Fixed or Fill the Box),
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
    // False when the editor has its own region list, such as Theme mode's Objects list (#522).
    property bool regionPickerVisible: true
    // A note explaining why the region sets its own text color and draws no outline, as a stage
    // group pill does (#519). When set, the note replaces the Text Color and Outline controls, so
    // the user can't make an edit there that has no effect.
    property string colorNote: ""
    readonly property bool colorFixed: colorNote !== ""

    // How the text gets its size (#402), as a name in `scalings`.
    property string scaling: "shrink"
    // False for a stage template, whose text never grows (#402).
    property bool growthOffered: true
    // False for a box that never draws a list's markers (#600) and never scrolls (#599). Such a box is a stage box or a
    // box that shows a passage.
    property bool plainTextBox: true
    // Scrolling text is one line at its largest size, so the list, the scaling, the line height and the horizontal
    // alignment have no effect on it. These settings keep their values.
    readonly property bool scrolls: plainTextBox && (style?.scroll?.direction ?? "none") !== "none"
    readonly property bool scrollOverridden: ["scroll.direction", "scroll.speed"].some(p => panel.overridden.includes(p))
    readonly property bool scrollMixed: ["scroll.direction", "scroll.speed"].some(p => panel.mixed.includes(p))

    property bool outlineExpanded: false
    property bool shadowExpanded: false

    signal regionChosen(string id)
    signal edited(string path, var value)
    signal textSizeEdited(real maxSize, bool fixed)
    signal scalingChosen(string scaling)   // a name in `scalings`
    signal scalingResetRequested()
    signal resetRequested(string path)
    signal copyStyleRequested()
    signal pasteStyleRequested()
    signal outlineToggled()
    signal shadowToggled()

    readonly property real maxSizeVal: style && style.maxSize !== undefined ? style.maxSize : 0.085
    readonly property real minSizeVal: style && style.minSize !== undefined ? style.minSize : 0.035
    // The names that textScalingFromName in core/template/template.h accepts, in menu order.
    readonly property list<string> scalings: growthOffered ? ["shrink", "fixed", "fill"] : ["shrink", "fixed"]
    readonly property bool isBold: (style && style.weight !== undefined ? style.weight : 400) >= 700
    readonly property bool isItalic: !!(style && style.italic)
    readonly property bool isUnderline: !!(style && style.underline)
    readonly property bool isStrikeout: !!(style && style.strikeout)
    readonly property bool formatOverridden: ["italic", "underline", "strikeout"].some(p => panel.overridden.includes(p))
    readonly property bool formatMixed: ["italic", "underline", "strikeout"].some(p => panel.mixed.includes(p))
    readonly property bool spacingOverridden: ["lineHeight", "letterSpacing"].some(p => panel.overridden.includes(p))
    readonly property bool outlineOverridden: ["outline.color", "outline.width"].some(p => panel.overridden.includes(p))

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
        visible: panel.regionPickerVisible && panel.regions.length > 1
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
                panel.textSizeEdited(frac, panel.scaling === "fixed")
            }

            HoverHandler { id: sizeHover }
            VTooltip {
                visible: sizeHover.hovered && panel.scaling === "fill"
                text: "Sets where the lines break. The text then grows to fill the box."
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
        resetMenuText: "Reset Italic, Underline & Strikeout"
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
                            enabled: !panel.scrolls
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

    // A marker before each line (#600).
    VInspectorRow {
        objectName: "listRow"
        visible: panel.plainTextBox
        enabled: panel.editable && !panel.scrolls
        Layout.fillWidth: true
        label: "List"
        labelWidth: 74
        overridden: panel.isOverridden("list")
        mixed: panel.isMixed("list")
        resetObjectName: "reset_list"
        onResetRequested: panel.resetRequested("list")

        VComboBox {
            objectName: "listChoice"
            Layout.fillWidth: true
            textRole: "text"
            valueRole: "value"
            model: [
                { text: "None", value: "none" },
                { text: "Bullets", value: "bullet" },
                { text: "Numbers", value: "number" }
            ]
            currentIndex: Math.max(0, indexOfValue(panel.style.list ?? "none"))
            onActivated: panel.edited("list", currentValue)
        }
    }

    // Text that moves through its box as one line (#599).
    VInspectorRow {
        objectName: "scrollRow"
        visible: panel.plainTextBox
        enabled: panel.editable
        Layout.fillWidth: true
        label: "Scroll"
        labelWidth: 74
        overridden: panel.scrollOverridden
        mixed: panel.scrollMixed
        resetObjectName: "reset_scroll"
        onResetRequested: panel.resetRequested("scroll")

        VComboBox {
            objectName: "scrollChoice"
            Layout.fillWidth: true
            textRole: "text"
            valueRole: "value"
            model: [
                { text: "Off", value: "none" },
                { text: "Left", value: "left" },
                { text: "Right", value: "right" }
            ]
            currentIndex: Math.max(0, indexOfValue(panel.style.scroll?.direction ?? "none"))
            onActivated: panel.edited("scroll.direction", currentValue)
        }
    }

    VInspectorRow {
        objectName: "scrollSpeedRow"
        visible: panel.scrolls
        enabled: panel.editable
        Layout.fillWidth: true
        label: "Speed"
        labelWidth: 74
        showReset: false

        VSlider {
            objectName: "scrollSpeedSlider"
            Layout.fillWidth: true
            from: 0.02
            to: 0.5
            value: panel.style.scroll?.speed ?? 0.1
            onMoved: panel.edited("scroll.speed", Math.round(value * 100) / 100)

            HoverHandler { id: speedHover }
            VTooltip {
                visible: speedHover.hovered
                text: "How much of the output's width the text moves each second"
            }
        }
        Label {
            text: Math.round((panel.style.scroll?.speed ?? 0.1) * 100) + "%/s"
            font: Theme.fontMonoCaption
            color: Theme.textSecondary
            Layout.preferredWidth: 42
        }
    }

    Label {
        objectName: "scrollHint"
        Layout.fillWidth: true
        visible: panel.scrolls
        text: "Moves on the live outputs."
        wrapMode: Text.WordWrap
        font: Theme.fontCaption
        color: Theme.textSecondary
    }

    Label {
        objectName: "textColorNote"
        Layout.fillWidth: true
        visible: panel.colorFixed
        text: panel.colorNote
        wrapMode: Text.WordWrap
        color: Theme.textSecondary
    }

    // Text Color (preserves objectName "reset_color" for tst_songeditor).
    VInspectorRow {
        objectName: "textColorRow"
        visible: !panel.colorFixed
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

    // Scaling (Shrink to Fit, Fixed or Fill the Box). A choice can change minSize and growToFit.
    VInspectorRow {
        enabled: panel.editable && !panel.scrolls
        Layout.fillWidth: true
        label: "Scaling"
        labelWidth: 74
        overridden: panel.isOverridden("minSize") || panel.isOverridden("growToFit")
        mixed: panel.isMixed("minSize") || panel.isMixed("growToFit")
        resetObjectName: "reset_minSize"
        onResetRequested: panel.scalingResetRequested()

        VComboBox {
            id: scalingChoice
            objectName: "textScalingChoice"
            Layout.fillWidth: true
            model: ["Shrink to Fit", "Fixed", "Fill the Box"].slice(0, panel.scalings.length)
            currentIndex: panel.scalings.indexOf(panel.scaling)
            function resync() { currentIndex = Qt.binding(() => panel.scalings.indexOf(panel.scaling)) }
            onActivated: idx => {
                panel.scalingChosen(panel.scalings[idx])
                Qt.callLater(resync)
            }
        }
    }

    VInspectorRow {
        enabled: panel.editable && !panel.scrolls
        Layout.fillWidth: true
        visible: panel.scaling !== "fixed"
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
        enabled: panel.editable && !panel.scrolls
        Layout.fillWidth: true
        label: "Align"
        labelWidth: 74
        overridden: panel.isOverridden("align")
        mixed: panel.isMixed("align")
        resetObjectName: "reset_align"
        onResetRequested: panel.resetRequested("align")

        VSegmentedControl {
            objectName: "textHAlignControl"
            opacity: panel.scrolls ? Theme.disabledOpacity : 1   // the bar doesn't dim itself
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
        visible: !panel.colorFixed
        title: "Outline"
        expanded: panel.outlineExpanded
        hasOverride: panel.outlineOverridden
        onToggled: panel.outlineToggled()
    }

    ColumnLayout {
        enabled: panel.editable
        Layout.fillWidth: true
        Layout.leftMargin: Theme.xs
        visible: panel.outlineExpanded && !panel.colorFixed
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
    ShadowSection {
        prefix: "shadow"
        colorTooltip: "Shadow color"
        value: panel.style.shadow
        overridden: panel.overridden
        mixed: panel.mixed
        expanded: panel.shadowExpanded
        editable: panel.editable
        labelWidth: 68
        refHeight: panel.refHeight
        onToggled: panel.shadowToggled()
        onEdited: (path, value) => panel.edited(path, value)
        onResetRequested: path => panel.resetRequested(path)
        onColorRequested: (path, current) => {
            colorDialog.selectedColor = current
            colorDialog.apply = c => panel.edited(path, c)
            colorDialog.open()
        }
    }
}
