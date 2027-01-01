pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The slide editor (#177-#181) for any SlideSession: songs, and readings (#206), whose slides
// come from the Bible and are shown but not edited (session.slidesEditable). Three panes:
// Left: grouped 16:9 slide strip + pinned Objects panel (SlideStrip).
// Center: interactive WYSIWYG 16:9 canvas with 8-handle drag, magnetic center snap, inline
//         text editing, and status bar (SlideCanvas).
// Right: context-aware tabbed inspector ([<document> | Slide] or [Box | Text]) + Show footer
//        (SlideInspector). The document tab is `documentPanel`, which the adapter supplies
//        (EditView's SongDocumentPanel).
FocusScope {
    id: shell

    required property SlideSession session
    // The output's width divided by its height.
    property real aspect: 16 / 9
    // The canvas's width divided by its height. It comes from the active slide's template (#603), or from the output
    // if the template has no shape.
    readonly property real canvasAspect: activeSlide ? activeSlide.content.aspectOn(aspect) : aspect
    property bool objectSelected: false
    // The Box tab's aspect-ratio lock (#400). It applies to both the canvas and the size fields and isn't saved.
    property bool aspectLocked: false
    property string problems
    property slideContent emptyContent
    // The inspector's first tab. Its item must have applyPendingFields(), which applies what's
    // typed in it; the shell calls it before every save, slide change and document switch.
    property Component documentPanel
    property string documentTabTitle: "Document"
    property string documentTabObjectName: "documentInspectorTab"
    property var groupPresets: []   // labels for the strip's Add Group menu
    property alias groupsEditable: slideStrip.groupsEditable
    readonly property var documentItem: inspector.documentItem   // what documentPanel made
    signal groupCommandRequested(string command, string groupId)   // as the strip's
    // Set once, not bound: a binding would follow `changed` before onChanged could compare.
    property string _trackedDocumentId
    Component.onCompleted: _trackedDocumentId = session.documentId

    // The session needs the output's width divided by its height to place a turned box (#401).
    Binding {
        target: shell.session
        property: "outputAspect"
        value: shell.aspect
        restoreMode: Binding.RestoreNone
    }

    signal showRequested()
    signal labelSettingsRequested()   // the list of slide labels in Settings

    readonly property int activeSlideIndex: {
        const slides = shell.session.previewSlides
        if (slides.length === 0)
            return -1
        const key = shell.session.activeSlideKey
        if (key !== "") {
            for (let i = 0; i < slides.length; ++i) {
                if (slides[i].key === key)
                    return i
            }
        }
        return 0
    }

    readonly property var activeSlide: activeSlideIndex >= 0 ? shell.session.previewSlides[activeSlideIndex] : null

    // Applies text that has been typed but not applied yet. It can be in the canvas's inline text, the
    // inspector's fields or the document panel's fields.
    function applyTyping() {
        stageCanvas.commitInlineEdit()
        inspector.applyPendingFields()
    }

    function commitPending() {
        shell.applyTyping()
        shell.session.flush()
    }

    // Selects a box for the canvas and the inspector, and the slide on the canvas if none is selected.
    function pickBox(regionId: string) {
        if (shell.session.activeSlideKey === "")
            return
        if (!shell.session.slidesEditable) {   // shown, not edited
            shell.session.regionId = regionId
            return
        }
        shell.pickShownSlide()
        shell.session.regionId = regionId
        shell.objectSelected = true
        stageCanvas.forceActiveFocus()
    }

    // Selects the slide on the canvas if none is selected.
    function pickShownSlide() {
        stageCanvas.commitInlineEdit()
        if (shell.session.selectedKeys.length === 0) {
            inspector.applyPendingFields()
            shell.session.selectSlide(shell.session.activeSlideKey, false)
        }
    }

    SlideSurfaceMenu {
        id: surfaceMenu
        objectName: "slideSurfaceMenu"
        session: shell.session
        activeSlide: shell.activeSlide
        onSlidePicked: shell.pickShownSlide()
        onBackgroundRequested: backgroundPicker.pick(shell.session.slideBackgroundId,
                                                     id => shell.session.setSlideBackground(id),
                                                     shell.session.slideBackgroundMixed)
    }

    SlideBoxMenu {
        id: boxMenu
        objectName: "slideBoxMenu"
        session: shell.session
        onBoxPicked: id => shell.pickBox(id)
        onTextEditRequested: stageCanvas.startInlineEdit()
    }

    // Shows the document tab, and puts the focus in one of its fields.
    function editInDocument(field: TextField) {
        shell.objectSelected = false
        inspector.editInDocument(field)
    }

    // Runs the Edit menu's command on a slide (#558).
    function runOnSlide(command: string, slideKey: string) {
        slideStrip.run(command, slideKey)
    }

    // Enables or disables the selected slides. It asks first if that would take the live slide off the
    // screen (#580).
    function setSlideEnabled(enabled: bool) {
        const document = shell.session.documentId
        airEditDialog.run(shell.session.selectedKeys.length > 1 ? "Disable these slides?" : "Disable this slide?", "Disable",
                          air => !enabled && air.disabling({ [document]: shell.session.selectedKeys }),
                          () => {
                              shell.applyTyping()
                              shell.session.setSlideEnabled(enabled)
                          })
    }

    AirEditDialog {
        id: airEditDialog
        objectName: "disableLiveSlideDialog"
    }

    // Marks the live slide in the strip, and says above the canvas that the document is live (#578).
    LiveDocument {
        id: liveDocument
        documentId: shell.session.documentId
        slides: slideStrip.slideRows.map(r => r.slide)
    }

    // For the document panel's background pickers too.
    function pickBackground(currentId: string, onChosen: var) {
        backgroundPicker.pick(currentId, onChosen)
    }

    Connections {
        target: shell.session
        function onLeavingDocument() {
            shell.applyTyping()
        }
        // Another document is open: leavingDocument already applied the old one's typing,
        // so only the view state resets here (a write now would land in the new document).
        function onChanged() {
            if (shell.session.documentId !== shell._trackedDocumentId) {
                shell._trackedDocumentId = shell.session.documentId
                shell.objectSelected = false
            }
        }
        function onSelectionChanged() {
            if (shell.session.selectedKeys.length === 0)
                shell.objectSelected = false
        }
    }

    BackgroundPicker {
        id: backgroundPicker
        objectName: "slideEditorBackgroundPicker"
    }

    EditorSplit {
        anchors.fill: parent
        focus: true

        // Pane 1: grouped slide strip + bottom Objects panel.
        leftPane: SlideStrip {
            id: slideStrip
            anchors.fill: parent
            session: shell.session
            aspect: shell.aspect
            activeSlide: shell.activeSlide
            liveRow: liveDocument.row
            objectSelected: shell.objectSelected
            groupPresets: shell.groupPresets
            onGroupCommandRequested: (command, groupId) => shell.groupCommandRequested(command, groupId)
            onBeforeMutate: {
                shell.applyTyping()
            }
            onSlideEnabledRequested: enabled => shell.setSlideEnabled(enabled)
            onRegionPicked: id => shell.pickBox(id)
            boxMenuFor: id => boxMenu.forBox(id)
            onRegionCleared: {
                stageCanvas.commitInlineEdit()
                shell.objectSelected = false
            }
            onLabelSettingsRequested: shell.labelSettingsRequested()
        }

        // Pane 2: interactive WYSIWYG 16:9 stage canvas + bottom status bar.
        canvasPane: SlideCanvas {
            id: stageCanvas
            anchors.fill: parent
            focus: true
            session: shell.session
            aspect: shell.canvasAspect
            aspectLocked: shell.aspectLocked
            activeSlide: shell.activeSlide
            activeSlideIndex: shell.activeSlideIndex
            objectSelected: shell.objectSelected
            problems: shell.problems
            live: liveDocument.live
            emptyContent: shell.emptyContent
            boxMenuFor: id => boxMenu.forBox(id)
            // A reading's slides can't be changed, so a right-click there is about the canvas.
            surfaceMenuFor: () => shell.activeSlide && shell.session.slidesEditable ? surfaceMenu.forSlide() : null
            onBeforeMutate: inspector.applyPendingFields()
            onObjectPicked: regionId => {
                shell.session.regionId = regionId
                shell.objectSelected = shell.session.slidesEditable
            }
            onObjectCleared: shell.objectSelected = false
            onSelectionCleared: {
                inspector.applyPendingFields()
                shell.session.clearSelection()
                shell.objectSelected = false
            }
            onFocusCanvasRequested: stageCanvas.forceActiveFocus()
        }

        // Pane 3: context-aware tabbed right inspector + pinned Show footer.
        inspectorPane: SlideInspector {
            id: inspector
            anchors.fill: parent
            session: shell.session
            aspect: shell.canvasAspect
            aspectLocked: shell.aspectLocked
            onAspectLockToggled: shell.aspectLocked = !shell.aspectLocked
            objectSelected: shell.objectSelected
            documentPanel: shell.documentPanel
            documentTabTitle: shell.documentTabTitle
            documentTabObjectName: shell.documentTabObjectName
            onBeforeMutate: {
                shell.applyTyping()
            }
            onBackgroundPickRequested: (currentId, onChosen, mixed) => backgroundPicker.pick(currentId, onChosen, mixed)
            onSlideEnabledRequested: enabled => shell.setSlideEnabled(enabled)
            onDoneRequested: {
                shell.applyTyping()
                shell.session.clearSelection()
                shell.objectSelected = false
            }
            onShowRequested: shell.showRequested()
            onLabelSettingsRequested: shell.labelSettingsRequested()
        }
    }
}
