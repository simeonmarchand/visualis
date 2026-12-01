pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// Edit mode (#158, #177, #178, #179): full-width 3-pane slide editor workspace.
// Left: grouped 16:9 slide strip + pinned Objects panel (SlideStrip).
// Center: interactive WYSIWYG 16:9 canvas with 8-handle drag, magnetic center snap, inline
//         text editing, and status bar (SlideCanvas).
// Right: context-aware tabbed inspector ([Song|Slide] or [Box|Text]) + Show footer (SlideInspector).
SongSessionView {
    id: view
    objectName: "editView"
    padding: 0
    // A song that couldn't open says why (#182).
    emptyPrompt: session.error !== "" ? session.error + " Return to Show or press ⌘F to search."
                                      : "No song selected — return to Show or press ⌘F to search"

    property real aspect: 16 / 9
    property bool objectSelected: false
    property string _trackedSongId: session.songId
    property slideContent emptyContent

    signal showRequested()
    signal themeRequested()

    readonly property bool dialogOpen: confirmDelete.visible || colorDialog.visible
                                       || backgroundPicker.visible || inspectorPane.dialogOpen

    readonly property int activeSlideIndex: {
        const slides = view.session.previewSlides
        if (slides.length === 0)
            return -1
        const key = view.session.activeSlideKey
        if (key !== "") {
            for (let i = 0; i < slides.length; ++i) {
                if (slides[i].key === key)
                    return i
            }
        }
        return 0
    }

    readonly property var activeSlide: activeSlideIndex >= 0 ? view.session.previewSlides[activeSlideIndex] : null

    function commitPending() {
        stageCanvas.commitInlineEdit()
        inspectorPane.applyPendingFields()
        view.session.flush()
    }

    function applyPendingFields() {
        inspectorPane.applyPendingFields()
    }

    Connections {
        target: view.session
        function onLeavingSong() {
            stageCanvas.commitInlineEdit()
            inspectorPane.applyPendingFields()
        }
        function onChanged() {
            if (view.session.songId !== view._trackedSongId) {
                stageCanvas.commitInlineEdit()
                view._trackedSongId = view.session.songId
                view.objectSelected = false
            }
        }
        function onSelectionChanged() {
            if (view.session.selectedKeys.length === 0)
                view.objectSelected = false
        }
    }

    BackgroundPicker {
        id: backgroundPicker
        objectName: "songBackgroundPicker"
    }

    ColorDialog {
        id: colorDialog
        property string groupId
        onAccepted: view.session.setGroupColor(groupId, selectedColor.toString())
    }

    // Styled like MediaDeleteDialog.
    Dialog {
        id: confirmDelete
        objectName: "confirmDelete"
        title: "Delete \"" + view.session.title + "\"?"
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: parent ? Math.min(440, parent.width - 48) : 440
        padding: 20
        onAccepted: view.session.deleteSong()

        Overlay.modal: Rectangle { color: Theme.scrim }
        background: Rectangle {
            radius: Theme.radiusLg
            color: Theme.bgElevated
            border.width: 1
            border.color: Theme.borderDefault
        }
        header: RowLayout {
            spacing: Theme.sm + 2
            VIcon {
                Layout.leftMargin: 20
                Layout.topMargin: Theme.lg
                name: "trash"
                size: 18
                color: Theme.live
            }
            Label {
                Layout.fillWidth: true
                Layout.rightMargin: 20
                Layout.topMargin: Theme.lg
                text: confirmDelete.title
                font: Theme.fontTitle
                color: Theme.textPrimary
                elide: Text.ElideMiddle
            }
        }
        contentItem: Label {
            text: "The song and its arrangements are removed from the library. What's on screen now stays."
            wrapMode: Text.WordWrap
            font: Theme.fontBody
            color: Theme.textSecondary
        }
        footer: RowLayout {
            spacing: Theme.sm
            VButton {
                Layout.leftMargin: 20
                Layout.bottomMargin: Theme.lg
                text: "Cancel"
                onClicked: confirmDelete.reject()
            }
            Item { Layout.fillWidth: true }
            VButton {
                Layout.rightMargin: 20
                Layout.bottomMargin: Theme.lg
                text: "Delete"
                iconName: "trash"
                variant: "danger"
                onClicked: confirmDelete.accept()
            }
        }
    }

    // Quick escape back to Show when Edit mode is opened without a song selected.
    VButton {
        visible: !view.session.loaded
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.verticalCenter
        anchors.topMargin: 24
        text: "Back to Show"
        iconName: "show"
        compact: true
        onClicked: view.showRequested()
    }

    SplitView {
        id: workspaceSplit
        anchors.fill: parent
        visible: view.session.loaded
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
            session: view.session
            aspect: view.aspect
            activeSlideText: view.activeSlide ? view.activeSlide.text : ""
            objectSelected: view.objectSelected
            onBeforeMutate: {
                stageCanvas.commitInlineEdit()
                inspectorPane.applyPendingFields()
            }
            onRegionPicked: id => {
                if (view.session.activeSlideKey === "")
                    return
                stageCanvas.commitInlineEdit()
                if (view.session.selectedKeys.length === 0) {
                    inspectorPane.applyPendingFields()
                    view.session.selectSlide(view.session.activeSlideKey, false)
                }
                view.session.regionId = id
                view.objectSelected = true
                stageCanvas.forceActiveFocus()
            }
            onRegionCleared: {
                stageCanvas.commitInlineEdit()
                view.objectSelected = false
            }
        }

        // Pane 2: interactive WYSIWYG 16:9 stage canvas + bottom status bar.
        SlideCanvas {
            id: stageCanvas
            focus: true
            SplitView.fillWidth: true
            SplitView.minimumWidth: 380
            session: view.session
            aspect: view.aspect
            activeSlide: view.activeSlide
            activeSlideIndex: view.activeSlideIndex
            objectSelected: view.objectSelected
            problems: view.problems
            emptyContent: view.emptyContent
            onBeforeMutate: inspectorPane.applyPendingFields()
            onObjectPicked: regionId => {
                view.session.regionId = regionId
                view.objectSelected = true
            }
            onObjectCleared: view.objectSelected = false
            onSelectionCleared: {
                inspectorPane.applyPendingFields()
                view.session.clearSelection()
                view.objectSelected = false
            }
            onFocusCanvasRequested: stageCanvas.forceActiveFocus()
        }

        // Pane 3: context-aware tabbed right inspector + pinned Show footer.
        SlideInspector {
            id: inspectorPane
            SplitView.preferredWidth: 340
            SplitView.minimumWidth: 300
            SplitView.maximumWidth: 440
            session: view.session
            aspect: view.aspect
            objectSelected: view.objectSelected
            onBeforeMutate: {
                stageCanvas.commitInlineEdit()
                inspectorPane.applyPendingFields()
            }
            onBackgroundPickRequested: (currentId, onChosen) => backgroundPicker.pick(currentId, onChosen)
            onGroupColorPickRequested: (groupId, currentColor) => {
                colorDialog.groupId = groupId
                colorDialog.selectedColor = currentColor
                colorDialog.open()
            }
            onDeleteSongRequested: confirmDelete.open()
            onDoneRequested: {
                stageCanvas.commitInlineEdit()
                inspectorPane.applyPendingFields()
                view.session.clearSelection()
                view.objectSelected = false
            }
            onThemeRequested: view.themeRequested()
            onShowRequested: view.showRequested()
        }
    }
}
