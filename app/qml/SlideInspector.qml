pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The slide editor's context-aware Right Inspector (#179, #181):
// - No text object selected -> [ <document> | Slide ] tabs; the document tab shows the
//   `documentPanel` the editor supplies (Song for songs)
// - Text object selected    -> [ Box  | Text  ] tabs
// Plus a pinned bottom footer with quick return to Show mode.
Rectangle {
    id: inspector
    objectName: "editInspector"
    color: Theme.bgPanel

    required property SlideSession session
    property real aspect: 16 / 9
    // The first tab when no object is selected: what the document has beyond its slides.
    // Its item must have applyPendingFields(). The inspector calls it along with its own.
    property Component documentPanel
    property string documentTabTitle: "Document"
    property string documentTabObjectName: "documentInspectorTab"
    readonly property var _documentItem: documentLoader.item
    property bool objectSelected: false

    // Active tab inside each context.
    property string contextATab: "document"   // "document" | "slide"
    property string contextBTab: "text"   // "box"  | "text"
    property bool outlineExpanded: false
    property bool shadowExpanded: false
    property bool fillExpanded: false
    property bool strokeExpanded: false
    property bool boxShadowExpanded: false
    // Whether a box resize keeps its aspect ratio (#400). The canvas shares this setting.
    property bool aspectLocked: false
    property bool notesExpanded: false
    property bool _syncingNotes: false
    property bool _notesDirty: false
    property string _trackedNotesSelection: ""
    property int _prevSelectedCount: 0

    readonly property int refWidth: Math.max(1, Math.round(1080 * inspector.aspect))
    readonly property int refHeight: 1080

    signal beforeMutate()
    signal backgroundPickRequested(string currentId, var onChosen)
    signal doneRequested()
    signal aspectLockToggled()
    signal showRequested()

    // Track slide selection transitions so clicking a slide opens the Slide tab and clearing
    // selection returns to the document tab cleanly.
    Connections {
        target: inspector.session
        function onSelectionChanged() {
            const n = inspector.session.selectedKeys.length
            if (n === 0)
                inspector.contextATab = "document"
            else if (inspector._prevSelectedCount === 0 && !inspector.objectSelected && inspector.session.slidesEditable)
                inspector.contextATab = "slide"
            inspector._prevSelectedCount = n
            const selKey = inspector.session.selectedKeys.join(",")
            if (selKey !== inspector._trackedNotesSelection || !notesField.activeFocus) {
                inspector._trackedNotesSelection = selKey
                inspector.syncNotesField()
            }
        }
        function onChanged() {
            const n = inspector.session.selectedKeys.length
            if (n === 0 && inspector.contextATab === "slide")
                inspector.contextATab = "document"
            inspector._prevSelectedCount = n
            if (!notesField.activeFocus)
                inspector.syncNotesField()
        }
    }

    onNotesExpandedChanged: {
        if (notesExpanded)
            syncNotesField()
        else
            commitSlideNotes()
    }

    function syncNotesField() {
        inspector._syncingNotes = true
        notesField.text = inspector.session.slideNotes
        inspector._notesDirty = false
        inspector._syncingNotes = false
    }

    function commitSlideNotes() {
        if (!inspector._notesDirty || inspector.session.selectedKeys.length === 0)
            return
        inspector._notesDirty = false
        inspector.session.setSlideNotes(notesField.text)
    }

    // Reads every pending document-tab & Slide Notes text field before any save/rename/navigation.
    function applyPendingFields() {
        commitSlideNotes()
        const item = inspector._documentItem
        if (item)
            item.applyPendingFields()
    }

    component SectionLabel: Label {
        font: Theme.fontSection
        color: Theme.textSecondary
    }

    // Left hairline border
    Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        width: 1
        color: Theme.borderSubtle
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0

        // Context-aware top tab bar: [ <document> | Slide ] or [ Box | Text ].
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 42
            color: Theme.bgWindow

            VSegmentedControl {
                id: inspectorTabs
                objectName: "inspectorTabs"
                anchors.fill: parent
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.md
                anchors.topMargin: Theme.xs + 2
                anchors.bottomMargin: Theme.xs + 2
                compact: true
                segmentFocusPolicy: Qt.NoFocus
                model: inspector.objectSelected
                    ? [{ text: "Box", value: "box" }, { text: "Text", value: "text" }]
                    : inspector.session.slidesEditable
                    ? [{ text: inspector.documentTabTitle, value: "document" }, { text: "Slide", value: "slide" }]
                    : [{ text: inspector.documentTabTitle, value: "document" }]   // a reading's slides are the Bible's
                currentIndex: inspector.objectSelected
                    ? (inspector.contextBTab === "box" ? 0 : 1)
                    : (inspector.contextATab === "document" ? 0 : 1)
                onActivated: idx => {
                    if (inspector.objectSelected) {
                        inspector.contextBTab = idx === 0 ? "box" : "text"
                    } else if (idx === 0) {
                        inspector.contextATab = "document"
                    } else {
                        inspector.beforeMutate()
                        if (inspector.session.selectedKeys.length === 0 && inspector.session.activeSlideKey !== "")
                            inspector.session.selectSlide(inspector.session.activeSlideKey, false)
                        if (inspector.session.selectedKeys.length > 0)
                            inspector.contextATab = "slide"
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.borderSubtle
            }
        }

        // Tab content stack.
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // Context A1: the document tab (EditView's is the Song tab).
            ScrollView {
                objectName: inspector.documentTabObjectName
                anchors.fill: parent
                anchors.margins: Theme.md
                visible: !inspector.objectSelected && inspector.contextATab === "document"
                contentWidth: availableWidth
                clip: true
                ScrollBar.vertical: VScrollBar {}

                Loader {
                    id: documentLoader
                    width: parent.width
                    sourceComponent: inspector.documentPanel
                }
            }

            // Context A2: Slide tab (preserves objectName "slideStyle" for tst_songeditor).
            ColumnLayout {
                objectName: "slideStyle"
                anchors.fill: parent
                anchors.margins: Theme.md
                visible: !inspector.objectSelected && inspector.contextATab === "slide" && inspector.session.selectedKeys.length > 0
                spacing: Theme.sm

                RowLayout {
                    Layout.fillWidth: true
                    SectionLabel {
                        Layout.fillWidth: true
                        text: inspector.session.selectedKeys.length === 1 ? "Slide overrides" : inspector.session.selectedKeys.length + " slides"
                    }
                    VButton {
                        objectName: "resetSlides"
                        text: "Reset all"
                        compact: true
                        enabled: inspector.session.overriddenProperties.length > 0 || inspector.session.slideTransitionOverridden
                            || inspector.session.slideTemplateId !== ""
                        onClicked: inspector.session.resetSlides()
                    }
                    VButton {
                        text: "Done"
                        compact: true
                        variant: "primary"
                        onClicked: inspector.doneRequested()
                    }
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.vertical: VScrollBar {}

                    ColumnLayout {
                        width: parent.width
                        spacing: Theme.md

                        // Slide metadata (#180): Enabled & per-slide Background override.
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: Theme.sm

                            VInspectorRow {
                                Layout.fillWidth: true
                                label: "Enabled"
                                labelWidth: 74
                                overridden: !inspector.session.slideEnabled
                                mixed: inspector.session.slideEnabledMixed
                                showReset: false

                                VCheckBox {
                                    objectName: "slideEnabledCheck"
                                    checked: inspector.session.slideEnabled
                                    onClicked: inspector.session.setSlideEnabled(checked)
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: inspector.session.slideEnabled ? "Shown in Show mode" : "Skipped in Show mode"
                                    font: Theme.fontCaption
                                    color: inspector.session.slideEnabled ? Theme.textTertiary : Theme.warning
                                    elide: Text.ElideRight
                                }
                            }

                            VInspectorRow {
                                Layout.fillWidth: true
                                label: "Background"
                                labelWidth: 74
                                overridden: inspector.session.slideBackgroundId !== ""
                                mixed: inspector.session.slideBackgroundMixed
                                resetObjectName: "reset_slideBackground"
                                resetTooltip: "Clear slide background"
                                onResetRequested: inspector.session.setSlideBackground("")

                                VButton {
                                    objectName: "slideBackgroundButton"
                                    Layout.fillWidth: true
                                    compact: true
                                    iconName: "image"
                                    text: inspector.session.slideBackgroundMixed
                                          ? "Mixed backgrounds…"
                                          : (inspector.session.slideBackgroundId !== "" ? "Background set ✓" : "Choose background…")
                                    onClicked: inspector.backgroundPickRequested(
                                        inspector.session.slideBackgroundId,
                                        id => inspector.session.setSlideBackground(id))
                                }
                            }
                        }

                        TransitionControls {
                            objectName: "slideTransition"
                            label: "Transition"
                            maxMs: inspector.session.maxTransitionMs
                            transition: inspector.session.slideTransition
                            overridden: inspector.session.slideTransitionOverridden
                            mixed: inspector.session.slideTransitionMixed
                            onEdited: change => inspector.session.setSlideTransition(change)
                            onResetRequested: inspector.session.resetSlideTransition()
                        }

                        TextStylePanel {
                            id: slideTextPanel
                            Layout.fillWidth: true
                            style: inspector.session.slideStyle
                            regions: inspector.session.regions
                            regionId: inspector.session.regionId
                            overridden: inspector.session.overriddenProperties
                            mixed: inspector.session.mixedProperties
                            hasCopiedStyle: inspector.session.hasCopiedStyle
                            refHeight: inspector.refHeight
                            outlineExpanded: inspector.outlineExpanded
                            shadowExpanded: inspector.shadowExpanded
                            onRegionChosen: id => {
                                inspector.beforeMutate()
                                inspector.session.regionId = id
                            }
                            onEdited: (path, value) => inspector.session.setSlideProperty(path, value)
                            onTextSizeEdited: (sz, fixed) => inspector.session.setSlideTextSize(sz, fixed)
                            onFixedScalingToggled: fixed => inspector.session.setSlideFixedScaling(fixed)
                            onResetRequested: path => inspector.session.resetSlideProperty(path)
                            onCopyStyleRequested: inspector.session.copySlideStyle()
                            onPasteStyleRequested: inspector.session.pasteSlideStyle()
                            onOutlineToggled: inspector.outlineExpanded = !inspector.outlineExpanded
                            onShadowToggled: inspector.shadowExpanded = !inspector.shadowExpanded
                        }
                    }
                }
            }

            // Context B1: Box tab (Quick Align + X/Y/W/H in reference px).
            ColumnLayout {
                objectName: "boxInspectorTab"
                anchors.fill: parent
                anchors.margins: Theme.md
                visible: inspector.objectSelected && inspector.contextBTab === "box"
                spacing: Theme.sm

                RowLayout {
                    Layout.fillWidth: true
                    SectionLabel {
                        Layout.fillWidth: true
                        text: "Box layout"
                    }
                    VButton {
                        text: "Done"
                        compact: true
                        variant: "primary"
                        onClicked: inspector.doneRequested()
                    }
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.vertical: VScrollBar {}

                    BoxStylePanel {
                        id: boxStylePanel
                        width: parent.width
                        style: inspector.session.slideStyle
                        overridden: inspector.session.overriddenProperties
                        mixed: inspector.session.mixedProperties
                        refWidth: inspector.refWidth
                        refHeight: inspector.refHeight
                        fillExpanded: inspector.fillExpanded
                        strokeExpanded: inspector.strokeExpanded
                        shadowExpanded: inspector.boxShadowExpanded
                        aspectLocked: inspector.aspectLocked
                        onAlignRequested: edge => inspector.session.alignSelectedFrame(edge)
                        onEdited: (path, value) => inspector.session.setSlideProperty(path, value)
                        onResetRequested: path => inspector.session.resetSlideProperty(path)
                        onResetBoxRequested: inspector.session.resetSlideFrame()
                        onFillToggled: inspector.fillExpanded = !inspector.fillExpanded
                        onStrokeToggled: inspector.strokeExpanded = !inspector.strokeExpanded
                        onShadowToggled: inspector.boxShadowExpanded = !inspector.boxShadowExpanded
                        onAspectLockToggled: inspector.aspectLockToggled()
                        onResizeRequested: (orientation, size) => inspector.session.resizeSelectedFrame(orientation, size, inspector.aspectLocked)
                    }
                }
            }

            // Context B2: Text tab (Copy/Paste Style, Font, Size, Color, Alignment, Outline, Shadow).
            ColumnLayout {
                objectName: "textInspectorTab"
                anchors.fill: parent
                anchors.margins: Theme.md
                visible: inspector.objectSelected && inspector.contextBTab === "text"
                spacing: Theme.sm

                RowLayout {
                    Layout.fillWidth: true
                    SectionLabel {
                        Layout.fillWidth: true
                        text: inspector.session.selectedKeys.length === 1 ? "Text style" : inspector.session.selectedKeys.length + " slides · Text"
                    }
                    VButton {
                        text: "Reset all"
                        compact: true
                        enabled: inspector.session.overriddenProperties.length > 0 || inspector.session.slideTransitionOverridden
                            || inspector.session.slideTemplateId !== ""
                        onClicked: inspector.session.resetSlides()
                    }
                    VButton {
                        text: "Done"
                        compact: true
                        variant: "primary"
                        onClicked: inspector.doneRequested()
                    }
                }

                // This puts an added box with the slide's own text back on the template's text (#504).
                VButton {
                    objectName: "useTemplateText"
                    Layout.fillWidth: true
                    text: "Use template's text"
                    compact: true
                    visible: inspector.session.slideRegionTextOverridden
                    onClicked: {
                        inspector.beforeMutate()
                        inspector.session.resetSlideRegionText()
                    }
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.vertical: VScrollBar {}

                    TextStylePanel {
                        id: objectTextPanel
                        width: parent.width
                        style: inspector.session.slideStyle
                        regions: inspector.session.regions
                        regionId: inspector.session.regionId
                        overridden: inspector.session.overriddenProperties
                        mixed: inspector.session.mixedProperties
                        hasCopiedStyle: inspector.session.hasCopiedStyle
                        refHeight: inspector.refHeight
                        outlineExpanded: inspector.outlineExpanded
                        shadowExpanded: inspector.shadowExpanded
                        onRegionChosen: id => {
                            inspector.beforeMutate()
                            inspector.session.regionId = id
                        }
                        onEdited: (path, value) => inspector.session.setSlideProperty(path, value)
                        onTextSizeEdited: (sz, fixed) => inspector.session.setSlideTextSize(sz, fixed)
                        onFixedScalingToggled: fixed => inspector.session.setSlideFixedScaling(fixed)
                        onResetRequested: path => inspector.session.resetSlideProperty(path)
                        onCopyStyleRequested: inspector.session.copySlideStyle()
                        onPasteStyleRequested: inspector.session.pasteSlideStyle()
                        onOutlineToggled: inspector.outlineExpanded = !inspector.outlineExpanded
                        onShadowToggled: inspector.shadowExpanded = !inspector.shadowExpanded
                    }
                }
            }
        }

        // Collapsible Slide Notes drawer (#180) feeding Stage Display RegionSource::Notes.
        Rectangle {
            id: notesDrawer
            objectName: "slideNotesDrawer"
            Layout.fillWidth: true
            Layout.preferredHeight: inspector.notesExpanded ? 132 : 0
            visible: inspector.notesExpanded
            color: Theme.bgWindow

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Theme.borderSubtle
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: 1
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.sm
                anchors.bottomMargin: Theme.sm
                spacing: Theme.xs

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.xs
                    spacing: Theme.xs

                    Label {
                        text: inspector.session.slideNotesMixed ? "Slide Notes (mixed)" : "Slide Notes"
                        font.family: Theme.fontSection.family
                        font.pixelSize: Theme.fontSection.pixelSize
                        font.weight: Theme.fontSection.weight
                        font.italic: inspector.session.slideNotesMixed
                        color: Theme.textSecondary
                        Layout.fillWidth: true
                    }

                    Label {
                        visible: inspector.session.selectedKeys.length > 0
                        text: notesField.text.length + "/" + inspector.session.maxSlideNotesLength
                        font: Theme.fontMonoCaption
                        color: notesField.text.length >= inspector.session.maxSlideNotesLength ? Theme.warning : Theme.textTertiary
                    }

                    VIconButton {
                        iconName: "x"
                        compact: true
                        focusPolicy: Qt.NoFocus
                        tooltipText: "Hide slide notes"
                        onClicked: inspector.notesExpanded = false
                    }
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    ScrollBar.vertical: VScrollBar {}

                    TextArea {
                        id: notesField
                        objectName: "slideNotesField"
                        wrapMode: TextArea.Wrap
                        enabled: inspector.session.selectedKeys.length > 0
                        placeholderText: inspector.session.selectedKeys.length > 0
                                         ? "Stage display notes for selected slide…"
                                         : "Select a slide to add stage notes"
                        font: Theme.fontBody
                        color: Theme.textPrimary
                        selectByMouse: true

                        onTextChanged: {
                            if (inspector._syncingNotes)
                                return
                            const limit = inspector.session.maxSlideNotesLength
                            if (text.length > limit) {
                                const pos = Math.min(cursorPosition, limit)
                                text = text.slice(0, limit)
                                cursorPosition = pos
                            }
                            inspector._notesDirty = true
                        }
                        onActiveFocusChanged: {
                            if (!activeFocus)
                                inspector.commitSlideNotes()
                        }
                    }
                }
            }
        }

        // Pinned bottom footer bar with Slide Notes drawer toggle and quick return to Show mode.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            color: Theme.bgWindow

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Theme.borderSubtle
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm
                spacing: Theme.xs + 2

                VButton {
                    objectName: "slideNotesToggle"
                    visible: inspector.session.slidesEditable
                    text: "Slide Notes"
                    iconName: "file-text"
                    compact: true
                    variant: inspector.notesExpanded ? "primary" : "ghost"
                    onClicked: {
                        if (!inspector.notesExpanded) {
                            if (inspector.session.selectedKeys.length === 0 && inspector.session.activeSlideKey !== "") {
                                inspector.beforeMutate()
                                inspector.session.selectSlide(inspector.session.activeSlideKey, false)
                            }
                        } else {
                            inspector.commitSlideNotes()
                        }
                        inspector.notesExpanded = !inspector.notesExpanded
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: inspector.session.selectedKeys.length > 0
                          ? (inspector.session.selectedKeys.length === 1 ? "1 selected" : inspector.session.selectedKeys.length + " selected")
                          : (inspector.session.previewSlides.length + (inspector.session.previewSlides.length === 1 ? " slide" : " slides"))
                    font: Theme.fontCaption
                    color: Theme.textTertiary
                    elide: Text.ElideRight
                }

                VButton {
                    objectName: "editBackToShow"
                    text: "Show"
                    iconName: "show"
                    compact: true
                    onClicked: inspector.showRequested()
                }
            }
        }
    }
}
