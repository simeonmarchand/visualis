pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Theme mode's right inspector (#554). The Template tab has the template's settings other than its
// boxes. The Box and Text tabs are for the selected box, and the sample text is in a drawer. All
// three tabs always show, because a template always has a box selected.
InspectorFrame {
    id: inspector
    objectName: "templateInspector"

    required property TemplateEditor editor
    property var regions: []   // editor.regions, read once per change
    // The selected box's style. During a drag it has the frame being dragged, as the canvas does.
    property var style: ({})
    property int refWidth: 1920
    property int refHeight: 1080
    // Whether a box resize keeps its aspect ratio (#400). The canvas shares this setting.
    property bool aspectLocked: false

    readonly property bool stageKind: editor.kind === "stage"
    readonly property bool lowerThirdKind: editor.kind === "lower_third"

    property string tab: "template"   // "template" | "box" | "text"
    property string _lastBoxTab: "text"

    // Applies what the user is typing before its field is hidden.
    signal beforeMutate()
    signal boxPicked(string regionId)
    signal aspectLockToggled()

    function openTab(name: string) {
        inspector.tab = name
        if (name !== "template")
            inspector._lastBoxTab = name
    }

    // The tab to show for the box just picked. It is the open tab, unless that's Template. Then it is
    // the last one used of the other two.
    function showBoxTab() {
        if (inspector.tab === "template")
            inspector.tab = inspector._lastBoxTab
    }

    // Selects the name so that the user can type a new one.
    function editName() {
        inspector.openTab("template")
        nameField.forceActiveFocus()
        nameField.selectAll()
    }

    // Opens the same thing as the Template tab's Background control.
    function pickBackground() {
        if (inspector.stageKind) {
            stageBackgroundDialog.selectedColor = inspector.editor.backgroundColor
            stageBackgroundDialog.open()
        } else {
            templateBackgroundPicker.pick(inspector.editor.backgroundId, id => inspector.editor.setBackgroundId(id))
        }
    }

    function applyName() {
        if (nameField.text !== inspector.editor.name)
            inspector.editor.rename(nameField.text)
    }

    // Turns "shadow.opacity" into {"shadow": {"opacity": v}}, the shape TemplateEditor.setStyle takes.
    function nested(path: string, value: var): var {
        const keys = path.split(".")
        let o = value
        for (let i = keys.length - 1; i >= 0; --i)
            o = {[keys[i]]: o}
        return o
    }

    tabs: [{ text: "Template", value: "template" }, { text: "Box", value: "box" }, { text: "Text", value: "text" }]
    currentTab: tabs.findIndex(t => t.value === inspector.tab)
    onTabActivated: index => {
        inspector.beforeMutate()
        inspector.openTab(tabs[index].value)
    }

    drawer: InspectorDrawer {
        id: sampleDrawer
        objectName: "sampleTextDrawer"
        title: "Sample text"
        closeTooltip: "Hide sample text"
        onExpandedChanged: inspector.beforeMutate()
        actions: VButton {
            objectName: "longLinesButton"
            compact: true
            text: "Long lines"
            onClicked: inspector.editor.sampleText = "Through many dangers, toils and snares, I have already come\n"
                                                     + "'Tis grace hath brought me safe thus far, and grace will lead me home\n"
                                                     + "The Lord has promised good to me, His word my hope secures\n"
                                                     + "He will my shield and portion be, as long as life endures"
        }

        // The frame is the layout item, not the text, so typing never moves or resizes it (#152).
        Rectangle {
            objectName: "sampleTextFrame"
            anchors.fill: parent
            radius: Theme.radiusSm
            color: Theme.bgSurface
            border.width: sampleText.activeFocus ? 1.5 : 1
            border.color: sampleText.activeFocus
                          ? Theme.accent
                          : (sampleText.hovered ? Theme.borderStrong : Theme.borderDefault)

            Behavior on border.color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }

            ScrollView {
                objectName: "sampleTextScroll"
                anchors.fill: parent
                anchors.margins: 1
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: VScrollBar {}

                TextArea {
                    id: sampleText
                    objectName: "sampleText"
                    font: Theme.fontBody
                    color: Theme.textPrimary
                    selectionColor: Theme.accentMuted
                    selectedTextColor: Theme.textPrimary
                    selectByMouse: true
                    padding: Theme.md - 2
                    wrapMode: TextArea.Wrap
                    background: Item {}
                    text: inspector.editor.sampleText
                    onTextChanged: inspector.editor.sampleText = text
                }
            }
        }
    }

    footerItems: [
        VButton {
            objectName: "sampleTextToggle"
            text: "Sample text"
            iconName: "file-text"
            compact: true
            variant: sampleDrawer.expanded ? "primary" : "ghost"
            onClicked: sampleDrawer.expanded = !sampleDrawer.expanded
        },
        Item { Layout.fillWidth: true }
    ]

    component Tab: ScrollView {
        required property string name
        anchors.fill: parent
        anchors.margins: Theme.md
        visible: inspector.tab === name
        contentWidth: availableWidth
        clip: true
        ScrollBar.vertical: VScrollBar {}
    }

    Tab {
        objectName: "themeTemplateTab"
        name: "template"

        ColumnLayout {
            width: parent.width
            enabled: !inspector.editor.builtIn
            spacing: Theme.sm

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.sm
                Label { text: "Name"; color: Theme.textPrimary }
                TextField {
                    id: nameField
                    objectName: "templateName"
                    Layout.fillWidth: true
                    placeholderText: "Name"
                    maximumLength: inspector.editor.maxTextLength
                    text: inspector.editor.name
                    onEditingFinished: inspector.editor.rename(text)
                }
            }

            // A stage template's background (#395).
            RowLayout {
                visible: inspector.stageKind
                Layout.fillWidth: true
                spacing: Theme.sm
                Label { text: "Background"; color: Theme.textPrimary; font.bold: true; Layout.fillWidth: true }
                VColorSwatch {
                    objectName: "stageBackgroundSwatch"
                    color: inspector.editor.backgroundColor
                    tooltipText: "Stage background color"
                    onClicked: inspector.pickBackground()
                }
                // No alpha, so the stage output can't show through.
                VColorDialog {
                    id: stageBackgroundDialog
                    objectName: "stageBackgroundDialog"
                    onAccepted: inspector.editor.setBackgroundColor(selectedColor.toString())
                }
            }

            // The shape the template is drawn at (#437, #603). A lower third always has the output's shape.
            RowLayout {
                visible: !inspector.lowerThirdKind
                Layout.fillWidth: true
                spacing: Theme.sm
                Label { text: "Size"; color: Theme.textPrimary; font.bold: true; Layout.fillWidth: true }
                VComboBox {
                    objectName: "templateSize"
                    Accessible.name: "Size, " + displayText
                    model: inspector.editor.shapes
                    textRole: inspector.stageKind ? "stageName" : "audienceName"
                    valueRole: "shape"
                    // A template file can hold a shape that isn't in the menu.
                    currentIndex: indexOfValue(inspector.editor.shape)
                    displayText: currentIndex < 0 ? inspector.editor.shape : currentText
                    onActivated: inspector.editor.shape = currentValue
                }
            }

            // A lower third is an overlay on the live background, so it has no background (#535).
            ColumnLayout {
                visible: !inspector.stageKind && !inspector.lowerThirdKind
                Layout.fillWidth: true
                spacing: Theme.sm

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    Label { text: "Background"; color: Theme.textPrimary; font.bold: true; Layout.fillWidth: true }
                    VButton {
                        objectName: "templateBackground"
                        text: inspector.editor.backgroundId !== "" ? "Background set ✓" : "Choose background…"
                        iconName: "image"
                        compact: true
                        onClicked: inspector.pickBackground()
                    }
                    BackgroundPicker {
                        id: templateBackgroundPicker
                        objectName: "templateBackgroundPicker"
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: "Slides show it when the service item, the slide, the section, and the song have no background."
                    wrapMode: Text.WordWrap
                    color: Theme.textSecondary
                }
            }

            // The safe area is the guide on the canvas that the Box align buttons align to.
            // A stage template has one too (#522).
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.sm
                Label { text: "Safe area (each side)"; color: Theme.textPrimary; font.bold: true }
                GridLayout {
                    columns: 2
                    columnSpacing: 6
                    Label { text: "Sides"; color: Theme.textPrimary }
                    PercentField {
                        objectName: "safeAreaX"
                        to: inspector.editor.maxSafeArea * 100
                        fraction: inspector.editor.safeAreaX
                        onFractionEdited: f => inspector.editor.setSafeArea(f, inspector.editor.safeAreaY)
                    }
                    Label { text: "Top, bottom"; color: Theme.textPrimary }
                    PercentField {
                        objectName: "safeAreaY"
                        to: inspector.editor.maxSafeArea * 100
                        fraction: inspector.editor.safeAreaY
                        onFractionEdited: f => inspector.editor.setSafeArea(inspector.editor.safeAreaX, f)
                    }
                }
            }

            // A stage template changes with a cut, so it has no transitions.
            ColumnLayout {
                visible: !inspector.stageKind
                Layout.fillWidth: true
                spacing: Theme.sm

                Label { text: "Transitions"; color: Theme.textPrimary; font.bold: true; Layout.topMargin: Theme.sm }
                TransitionControls {
                    objectName: "contentTransition"
                    label: inspector.lowerThirdKind ? "Lower third" : "Text"
                    maxMs: inspector.editor.maxTransitionMs
                    transition: inspector.editor.transitions.content
                    onEdited: change => inspector.editor.setTransition("content", change)
                }
                TransitionControls {
                    visible: !inspector.lowerThirdKind
                    objectName: "backgroundTransition"
                    label: "Background"
                    maxMs: inspector.editor.maxTransitionMs
                    transition: inspector.editor.transitions.background
                    onEdited: change => inspector.editor.setTransition("background", change)
                }
                Label {
                    visible: !inspector.lowerThirdKind
                    Layout.fillWidth: true
                    text: "Saved with the template. The background transition is used when the background is picked, cleared, or shown again."
                    wrapMode: Text.WordWrap
                    color: Theme.textSecondary
                }

                // Only a lyrics template has a credit line (#362).
                ColumnLayout {
                    objectName: "creditLine"
                    visible: inspector.editor.kind === "lyrics"
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    Label { text: "Credit line"; color: Theme.textPrimary; font.bold: true; Layout.topMargin: Theme.sm }
                    VComboBox {
                        objectName: "creditSlides"
                        Layout.fillWidth: true
                        model: [{ text: "Off", value: "none" }, { text: "First slide", value: "first" },
                                { text: "Last slide", value: "last" }, { text: "First and last slides", value: "first_and_last" }]
                        textRole: "text"
                        valueRole: "value"
                        currentIndex: indexOfValue(inspector.editor.creditSlides)
                        onActivated: inspector.editor.creditSlides = currentValue
                    }
                    Label {
                        Layout.fillWidth: true
                        text: "Shows a song's authors, copyright, and CCLI song number, with the CCLI license number from Settings. Style and place it as the Credit region."
                        wrapMode: Text.WordWrap
                        color: Theme.textSecondary
                    }
                }

                // Only a lower-third template chooses which outputs show it (#387).
                ColumnLayout {
                    objectName: "lowerThirdRouting"
                    visible: inspector.lowerThirdKind
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    Label { text: "Show on"; color: Theme.textPrimary; font.bold: true; Layout.topMargin: Theme.sm }
                    VComboBox {
                        objectName: "lowerThirdRoute"
                        Layout.fillWidth: true
                        model: [{ text: "Both (Main & Livestream)", value: "both" },
                                { text: "Main screen only", value: "main" },
                                { text: "Livestream only", value: "livestream" }]
                        textRole: "text"
                        valueRole: "value"
                        currentIndex: indexOfValue(inspector.editor.lowerThirdRoute)
                        onActivated: inspector.editor.lowerThirdRoute = currentValue
                    }
                    Label {
                        Layout.fillWidth: true
                        text: "Sets which outputs draw lower thirds using this template. Individual service items can override this from their menu."
                        wrapMode: Text.WordWrap
                        color: Theme.textSecondary
                    }
                }
            }
        }
    }

    Tab {
        objectName: "themeBoxTab"
        name: "box"

        ColumnLayout {
            width: parent.width
            enabled: !inspector.editor.builtIn
            spacing: Theme.sm

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.sm
                Label { text: "Name"; color: Theme.textPrimary }
                TextField {
                    objectName: "regionName"
                    Layout.fillWidth: true
                    placeholderText: inspector.editor.regionId
                    maximumLength: inspector.editor.maxTextLength
                    text: inspector.editor.regionName
                    onEditingFinished: inspector.editor.renameRegion(text)
                }
            }

            // What a stage box shows: its source, and a clock box's format (#394).
            ColumnLayout {
                visible: inspector.stageKind
                Layout.fillWidth: true
                spacing: Theme.sm
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    Label { text: "Shows"; color: Theme.textPrimary }
                    VComboBox {
                        objectName: "regionSource"
                        Layout.fillWidth: true
                        model: inspector.editor.sources
                        textRole: "name"
                        valueRole: "source"
                        // A source from a later version matches nothing and shows as such.
                        currentIndex: indexOfValue(inspector.editor.regionSource)
                        displayText: currentIndex < 0 ? "Unknown (from a later version)" : currentText
                        onActivated: inspector.editor.regionSource = currentValue
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    // A Message box shows {clock} in this format (#373).
                    visible: ["clock", "message"].includes(inspector.editor.regionSource)
                    spacing: Theme.sm
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.sm
                        Label { text: "Clock"; color: Theme.textPrimary }
                        VComboBox {
                            objectName: "clockHoursChoice"
                            Layout.fillWidth: true
                            model: [{text: "12-hour", twelveHour: true}, {text: "24-hour", twelveHour: false}]
                            textRole: "text"
                            valueRole: "twelveHour"
                            currentIndex: indexOfValue(inspector.editor.clockFormat.twelveHour)
                            onActivated: inspector.editor.setClockFormat({twelveHour: currentValue})
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.md
                        // A 24-hour clock shows no AM/PM, so the AM/PM checkbox shows unchecked.
                        VCheckBox {
                            objectName: "clockAmPm"
                            text: "AM/PM"
                            enabled: inspector.editor.clockFormat.twelveHour
                            checked: inspector.editor.clockFormat.twelveHour && inspector.editor.clockFormat.amPm
                            onClicked: inspector.editor.setClockFormat({amPm: checked})
                        }
                        VCheckBox {
                            objectName: "clockSeconds"
                            text: "Seconds"
                            checked: inspector.editor.clockFormat.seconds
                            onClicked: inspector.editor.setClockFormat({seconds: checked})
                        }
                        Item { Layout.fillWidth: true }
                    }
                }
            }

            // What a fixed-text box shows (#395).
            RowLayout {
                Layout.fillWidth: true
                visible: inspector.editor.regionSource === "fixed_text"
                spacing: Theme.sm
                Label { text: "Text"; color: Theme.textPrimary }
                TextField {
                    objectName: "fixedText"
                    Layout.fillWidth: true
                    placeholderText: inspector.stageKind ? "Shown on the stage" : "Shown on every slide"
                    maximumLength: inspector.editor.maxTextLength
                    text: inspector.editor.fixedText
                    onTextEdited: inspector.editor.setFixedText(text)
                }
            }

            BoxStylePanel {
                id: boxPanel
                Layout.fillWidth: true
                Layout.topMargin: Theme.sm
                style: inspector.style
                refWidth: inspector.refWidth
                refHeight: inspector.refHeight
                resettable: false
                lineFillOffered: !inspector.stageKind
                scrolls: textPanel.scrolls
                onAlignRequested: edge => inspector.editor.alignFrame(edge)
                onEdited: (path, value) => inspector.editor.setStyle(inspector.nested(path, value))
                onFillToggled: boxPanel.fillExpanded = !boxPanel.fillExpanded
                onStrokeToggled: boxPanel.strokeExpanded = !boxPanel.strokeExpanded
                onShadowToggled: boxPanel.shadowExpanded = !boxPanel.shadowExpanded
                aspectLocked: inspector.aspectLocked
                onAspectLockToggled: inspector.aspectLockToggled()
                onResizeRequested: (orientation, size) => inspector.editor.resizeFrame(orientation, size, inspector.aspectLocked)
            }
        }
    }

    Tab {
        objectName: "themeTextTab"
        name: "text"

        ColumnLayout {
            width: parent.width
            spacing: Theme.sm

            // Edit mode's text and box controls (#390). A template has no layer beneath it,
            // so no control shows a value as overridden or mixed.
            TextStylePanel {
                id: textPanel
                Layout.fillWidth: true
                // Mid-drag, the fields show the frame being dragged, as the canvas does.
                style: inspector.style
                scaling: inspector.editor.scaling
                regions: inspector.regions
                regionId: inspector.editor.regionId
                hasCopiedStyle: inspector.editor.hasCopiedStyle
                // The user picks a stage template's boxes in the Objects panel or on the canvas.
                // The other kinds have this picker as well, as in Edit mode.
                regionPickerVisible: !inspector.stageKind
                colorNote: inspector.editor.regionOnPill
                           ? "Group labels take their text color from the group's color, and have no outline."
                           : ""
                // A built-in's look can still be copied.
                editable: !inspector.editor.builtIn
                growthOffered: !inspector.stageKind
                plainTextBox: inspector.editor.plainTextBox
                refHeight: inspector.refHeight
                // A name being typed goes to the box it was typed for.
                onRegionChosen: id => inspector.boxPicked(id)
                onEdited: (path, value) => inspector.editor.setStyle(inspector.nested(path, value))
                onTextSizeEdited: (size, fixed) => inspector.editor.setTextSize(size, fixed)
                onScalingChosen: scaling => inspector.editor.setTextScaling(scaling)
                onCopyStyleRequested: inspector.editor.copyStyle()
                onPasteStyleRequested: inspector.editor.pasteStyle()
                onOutlineToggled: textPanel.outlineExpanded = !textPanel.outlineExpanded
                onShadowToggled: textPanel.shadowExpanded = !textPanel.shadowExpanded
            }
        }
    }
}
