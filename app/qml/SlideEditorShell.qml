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
        inspectorPane.applyPendingFields()
        shell.session.flush()
    }

    // For the document panel's background pickers too.
    function pickBackground(currentId: string, onChosen: var) {
        backgroundPicker.pick(currentId, onChosen)
    }

    Connections {
        target: shell.session
        function onLeavingDocument() {
            stageCanvas.commitInlineEdit()
            inspectorPane.applyPendingFields()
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

    SplitView {
        id: workspaceSplit
        anchors.fill: parent
        focus: true
        orientation: Qt.Horizontal

        handle: VSplitHandle {
            splitOrientation: Qt.Horizontal
        }

        // Pane 1: grouped slide strip + bottom Objects panel.
        SlideStrip {
            id: slideStrip
            SplitView.preferredWidth: 224
            SplitView.minimumWidth: 190
            SplitView.maximumWidth: 320
            session: shell.session
            aspect: shell.aspect
            activeSlideText: shell.activeSlide ? shell.activeSlide.text : ""
            activeSlideContent: shell.activeSlide ? shell.activeSlide.content : null
            objectSelected: shell.objectSelected
            groupPresets: shell.groupPresets
            onBeforeMutate: {
                stageCanvas.commitInlineEdit()
                inspectorPane.applyPendingFields()
            }
            onRegionPicked: id => {
                if (shell.session.activeSlideKey === "")
                    return
                if (!shell.session.slidesEditable) {   // shown, not edited
                    shell.session.regionId = id
                    return
                }
                stageCanvas.commitInlineEdit()
                if (shell.session.selectedKeys.length === 0) {
                    inspectorPane.applyPendingFields()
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
        }

        // Pane 2: interactive WYSIWYG 16:9 stage canvas + bottom status bar.
        SlideCanvas {
            id: stageCanvas
            focus: true
            SplitView.fillWidth: true
            SplitView.minimumWidth: 380
            session: shell.session
            aspect: shell.aspect
            aspectLocked: shell.aspectLocked
            activeSlide: shell.activeSlide
            activeSlideIndex: shell.activeSlideIndex
            objectSelected: shell.objectSelected
            problems: shell.problems
            emptyContent: shell.emptyContent
            onBeforeMutate: inspectorPane.applyPendingFields()
            onObjectPicked: regionId => {
                shell.session.regionId = regionId
                shell.objectSelected = shell.session.slidesEditable
            }
            onObjectCleared: shell.objectSelected = false
            onSelectionCleared: {
                inspectorPane.applyPendingFields()
                shell.session.clearSelection()
                shell.objectSelected = false
            }
            onFocusCanvasRequested: stageCanvas.forceActiveFocus()
        }

        // Pane 3: context-aware tabbed right inspector + pinned Show footer.
        SlideInspector {
            id: inspectorPane
            SplitView.preferredWidth: 340
            SplitView.minimumWidth: 300
            SplitView.maximumWidth: 440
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
                inspectorPane.applyPendingFields()
            }
            onBackgroundPickRequested: (currentId, onChosen) => backgroundPicker.pick(currentId, onChosen)
            onDoneRequested: {
                stageCanvas.commitInlineEdit()
                inspectorPane.applyPendingFields()
                shell.session.clearSelection()
                shell.objectSelected = false
            }
            onShowRequested: shell.showRequested()
        }
    }
}
