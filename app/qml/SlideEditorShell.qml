pragma ComponentBehavior: Bound
import QtQuick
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
    property real aspect: 16 / 9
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
    // Set once, not bound: a binding would follow `changed` before onChanged could compare.
    property string _trackedDocumentId
    Component.onCompleted: _trackedDocumentId = session.documentId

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

    // Applies what's typed in but not yet applied: the canvas's inline text, the inspector's
    // fields (the document panel's too), then saves.
    function commitPending() {
        stageCanvas.commitInlineEdit()
        inspector.applyPendingFields()
        shell.session.flush()
    }

    // Runs the Edit menu's command on a slide (#558).
    function runOnSlide(command: string, slideKey: string) {
        slideStrip.run(command, slideKey)
    }

    // Enables or disables the selected slides. It asks first if that would take the live slide off the
    // screen (#580).
    function setSlideEnabled(enabled: bool) {
        const several = shell.session.selectedKeys.length > 1
        airEditDialog.run(several ? "Disable these slides?" : "Disable this slide?",
                          "Disabling " + (several ? "them" : "it") + " changes the slide that's on screen now. Undo brings it back.",
                          "Disable",
                          () => !enabled && AirQuestions.disablingChangesAir(shell.session.documentId, shell.session.selectedKeys),
                          () => {
                              stageCanvas.commitInlineEdit()
                              inspector.applyPendingFields()
                              shell.session.setSlideEnabled(enabled)
                          })
    }

    AirEditDialog {
        id: airEditDialog
        objectName: "disableLiveSlideDialog"
    }

    // For the document panel's background pickers too.
    function pickBackground(currentId: string, onChosen: var) {
        backgroundPicker.pick(currentId, onChosen)
    }

    Connections {
        target: shell.session
        function onLeavingDocument() {
            stageCanvas.commitInlineEdit()
            inspector.applyPendingFields()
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
            objectSelected: shell.objectSelected
            groupPresets: shell.groupPresets
            onBeforeMutate: {
                stageCanvas.commitInlineEdit()
                inspector.applyPendingFields()
            }
            onSlideEnabledRequested: enabled => shell.setSlideEnabled(enabled)
            onRegionPicked: id => {
                if (shell.session.activeSlideKey === "")
                    return
                if (!shell.session.slidesEditable) {   // shown, not edited
                    shell.session.regionId = id
                    return
                }
                stageCanvas.commitInlineEdit()
                if (shell.session.selectedKeys.length === 0) {
                    inspector.applyPendingFields()
                    shell.session.selectSlide(shell.session.activeSlideKey, false)
                }
                shell.session.regionId = id
                shell.objectSelected = true
                stageCanvas.forceActiveFocus()
            }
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
            aspect: shell.aspect
            aspectLocked: shell.aspectLocked
            activeSlide: shell.activeSlide
            activeSlideIndex: shell.activeSlideIndex
            objectSelected: shell.objectSelected
            problems: shell.problems
            emptyContent: shell.emptyContent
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
            aspect: shell.aspect
            aspectLocked: shell.aspectLocked
            onAspectLockToggled: shell.aspectLocked = !shell.aspectLocked
            objectSelected: shell.objectSelected
            documentPanel: shell.documentPanel
            documentTabTitle: shell.documentTabTitle
            documentTabObjectName: shell.documentTabObjectName
            onBeforeMutate: {
                stageCanvas.commitInlineEdit()
                inspector.applyPendingFields()
            }
            onBackgroundPickRequested: (currentId, onChosen, mixed) => backgroundPicker.pick(currentId, onChosen, mixed)
            onSlideEnabledRequested: enabled => shell.setSlideEnabled(enabled)
            onDoneRequested: {
                stageCanvas.commitInlineEdit()
                inspector.applyPendingFields()
                shell.session.clearSelection()
                shell.objectSelected = false
            }
            onShowRequested: shell.showRequested()
            onLabelSettingsRequested: shell.labelSettingsRequested()
        }
    }
}
