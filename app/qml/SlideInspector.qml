pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The slide editor's context-aware Right Inspector (#179, #181):
// - No text object selected -> [ <document> | Slide ] tabs; the document tab shows the
//   `documentPanel` the editor supplies (Song for songs)
// - Text object selected    -> [ Box  | Text  ] tabs
// InspectorFrame draws the tab bar and the footer.
InspectorFrame {
    id: inspector
    objectName: "editInspector"

    required property SlideSession session
    property real aspect: 16 / 9   // the canvas's
    // The first tab when no object is selected: what the document has beyond its slides.
    // Its item must have applyPendingFields(). The inspector calls it along with its own.
    property Component documentPanel
    property string documentTabTitle: "Document"
    property string documentTabObjectName: "documentInspectorTab"
    readonly property var documentItem: documentLoader.item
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
    property bool _syncingNotes: false
    property bool _notesDirty: false
    property string _trackedNotesSelection: ""
    property int _prevSelectedCount: 0

    readonly property int refWidth: Math.max(1, Math.round(1080 * inspector.aspect))
    readonly property int refHeight: 1080

    signal beforeMutate()
    signal backgroundPickRequested(string currentId, var onChosen, bool mixed)
    signal doneRequested()
    signal labelSettingsRequested()   // the list of slide labels in Settings
    signal aspectLockToggled()
    signal slideEnabledRequested(bool enabled)   // for the selected slides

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
            if (selKey !== inspector._trackedNotesSelection || !notesField.FieldFocus.active) {
                inspector._trackedNotesSelection = selKey
                inspector.syncNotesField()
            }
        }
        function onChanged() {
            const n = inspector.session.selectedKeys.length
            if (n === 0 && inspector.contextATab === "slide")
                inspector.contextATab = "document"
            inspector._prevSelectedCount = n
            if (!notesField.FieldFocus.active)
                inspector.syncNotesField()
        }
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
        const item = inspector.documentItem
        if (item)
            item.applyPendingFields()
    }

    // Shows the document tab, scrolls to one of its fields and selects the field's text.
    function editInDocument(field: TextField) {
        if (!field)
            return
        inspector.contextATab = "document"
        const scroller = documentScroll.contentItem as Flickable
        const top = field.mapToItem(scroller.contentItem, 0, 0).y
        if (top < scroller.contentY || top + field.height > scroller.contentY + scroller.height)
            scroller.contentY = Math.max(0, Math.min(top - Theme.lg, scroller.contentHeight - scroller.height))
        field.forceActiveFocus()
        field.selectAll()
    }

    component SectionLabel: Label {
        font: Theme.fontSection
        color: Theme.textSecondary
    }

    tabs: inspector.objectSelected
        ? [{ text: "Box", value: "box" }, { text: "Text", value: "text" }]
        : inspector.session.slidesEditable
        ? [{ text: inspector.documentTabTitle, value: "document" }, { text: "Slide", value: "slide" }]
        : [{ text: inspector.documentTabTitle, value: "document" }]   // a reading's slides are the Bible's
    currentTab: inspector.objectSelected
        ? (inspector.contextBTab === "box" ? 0 : 1)
        : (inspector.contextATab === "document" ? 0 : 1)
    onTabActivated: index => {
        if (inspector.objectSelected) {
            inspector.contextBTab = index === 0 ? "box" : "text"
        } else if (index === 0) {
            inspector.contextATab = "document"
        } else {
            inspector.beforeMutate()
            if (inspector.session.selectedKeys.length === 0 && inspector.session.activeSlideKey !== "")
                inspector.session.selectSlide(inspector.session.activeSlideKey, false)
            if (inspector.session.selectedKeys.length > 0)
                inspector.contextATab = "slide"
        }
    }

    // Collapsible Slide Notes drawer (#180) feeding Stage Display RegionSource::Notes.
    drawer: InspectorDrawer {
        id: notesDrawer
        objectName: "slideNotesDrawer"
        title: inspector.session.slideNotesMixed ? "Slide Notes (mixed)" : "Slide Notes"
        titleItalic: inspector.session.slideNotesMixed
        closeTooltip: "Hide slide notes"
        onExpandedChanged: {
            if (expanded)
                inspector.syncNotesField()
            else
                inspector.commitSlideNotes()
        }
        actions: Label {
            visible: inspector.session.selectedKeys.length > 0
            text: notesField.text.length + "/" + inspector.session.maxSlideNotesLength
            font: Theme.fontMonoCaption
            color: notesField.text.length >= inspector.session.maxSlideNotesLength ? Theme.warning : Theme.textTertiary
        }

        ScrollView {
            anchors.fill: parent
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
                FieldFocus.onActiveChanged: {
                    if (!FieldFocus.active)
                        inspector.commitSlideNotes()
                }
            }
        }
    }

    footerItems: [
        VButton {
            objectName: "slideNotesToggle"
            visible: inspector.session.slidesEditable
            text: "Slide Notes"
            iconName: "file-text"
            compact: true
            variant: notesDrawer.expanded ? "primary" : "ghost"
            onClicked: {
                if (!notesDrawer.expanded) {
                    if (inspector.session.selectedKeys.length === 0 && inspector.session.activeSlideKey !== "") {
                        inspector.beforeMutate()
                        inspector.session.selectSlide(inspector.session.activeSlideKey, false)
                    }
                } else {
                    inspector.commitSlideNotes()
                }
                notesDrawer.expanded = !notesDrawer.expanded
            }
        },
        Label {
            Layout.fillWidth: true
            text: inspector.session.selectedKeys.length > 0
                  ? (inspector.session.selectedKeys.length === 1 ? "1 selected" : inspector.session.selectedKeys.length + " selected")
                  : (inspector.session.previewSlides.length + (inspector.session.previewSlides.length === 1 ? " slide" : " slides"))
            font: Theme.fontCaption
            color: Theme.textTertiary
            elide: Text.ElideRight
        }
    ]

    // Context A1: the document tab (EditView's is the Song tab).
    ScrollView {
        id: documentScroll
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
                enabled: inspector.session.slidesResettable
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

                // Slide metadata: Enabled, the per-slide Background override (#180), and Label (#405).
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
                            onClicked: {
                                const enabled = checked
                                checked = Qt.binding(() => inspector.session.slideEnabled)   // Cancel leaves it on
                                inspector.slideEnabledRequested(enabled)
                            }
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
                        resetMenuText: "Clear Slide Background"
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
                                id => inspector.session.setSlideBackground(id),
                                inspector.session.slideBackgroundMixed)
                        }
                    }

                    VInspectorRow {
                        id: labelRow
                        readonly property string shownName: SlideLabels.revision >= 0
                            ? SlideLabels.shown(labelMenu.slideLabel).name ?? "" : ""
                        Layout.fillWidth: true
                        label: "Label"
                        labelWidth: 74
                        enabled: inspector.session.slidesEditable
                        overridden: shownName !== "" || labelMenu.mixed
                        mixed: labelMenu.mixed
                        resetObjectName: "reset_slideLabel"
                        resetTooltip: "Remove the label"
                        resetMenuText: "Remove the Label"
                        onResetRequested: inspector.session.changeSlides({ label: {} })

                        VButton {
                            id: labelButton
                            objectName: "slideLabelButton"
                            Layout.fillWidth: true
                            compact: true
                            text: labelMenu.mixed ? "Mixed labels…"
                                : labelRow.shownName !== "" ? labelRow.shownName : "Choose label…"
                            onClicked: labelMenu.popup(labelButton, 0, labelButton.height)

                            SlideLabelMenu {
                                id: labelMenu
                                objectName: "slideInspectorLabelMenu"
                                settings: inspector.session.slideSettings
                                onChose: slideLabel => inspector.session.changeSlides({ label: slideLabel })
                                onEditLabelsRequested: inspector.labelSettingsRequested()
                            }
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
                    scaling: inspector.session.slideScaling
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
                    onScalingChosen: scaling => inspector.session.setSlideScaling(scaling)
                    onScalingResetRequested: inspector.session.resetSlideScaling()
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
                scrolls: objectTextPanel.scrolls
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
                objectName: "resetTextSlides"
                text: "Reset all"
                compact: true
                enabled: inspector.session.slidesResettable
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
                scaling: inspector.session.slideScaling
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
                onScalingChosen: scaling => inspector.session.setSlideScaling(scaling)
                onScalingResetRequested: inspector.session.resetSlideScaling()
                onResetRequested: path => inspector.session.resetSlideProperty(path)
                onCopyStyleRequested: inspector.session.copySlideStyle()
                onPasteStyleRequested: inspector.session.pasteSlideStyle()
                onOutlineToggled: inspector.outlineExpanded = !inspector.outlineExpanded
                onShadowToggled: inspector.shadowExpanded = !inspector.shadowExpanded
            }
        }
    }
}
