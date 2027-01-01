pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Edit mode (#158, #177-#181): the slide editor (SlideEditorShell) on the song session, with
// the Song tab (SongDocumentPanel) as its document panel and the song's own dialogs; or on a
// reading of the service (#206), with the Reading tab (PassageDocumentPanel).
SongSessionView {
    id: view
    objectName: "editView"
    padding: 0
    documentLoaded: showsReading ? readingSession.loaded : session.loaded
    // A song that couldn't open says why (#182).
    emptyPrompt: showsReading ? "That reading is no longer in the open service — return to Show."
               : session.error !== "" ? session.error + " Return to Show or press ⌘F to search."
               : "No song selected — return to Show or press ⌘F to search"

    property real aspect: 16 / 9
    property alias objectSelected: shell.objectSelected
    property slideContent emptyContent
    // A reading of the service (#206) instead of the song, while `showsReading`.
    required property PassageEditor readingSession
    property bool showsReading: false

    signal showRequested()
    signal themeRequested()
    signal labelSettingsRequested()   // as SlideEditorShell's

    // Main calls this on leaving what Edit shows: another mode or item, or quitting.
    function commitPending() {
        if (showsReading) {
            readingShell.commitPending()
            view.readingSession.leavingDocument()   // the Reading tab drops a live reading's typing, reported
        } else {
            shell.commitPending()
        }
    }

    // Runs the Edit menu's command on one of the song's slides (#558).
    function runOnSlide(command: string, slideKey: string) {
        shell.runOnSlide(command, slideKey)
    }

    VColorDialog {
        id: colorDialog
        property string groupId
        onAccepted: view.session.setGroupColor(groupId, selectedColor.toString())
    }

    SongDeleteDialog {
        id: confirmDelete
        objectName: "confirmDelete"
        onAccepted: view.session.deleteSong()
    }

    // Quick escape back to Show when Edit mode is opened without a song selected.
    VButton {
        visible: view.showsReading ? !view.readingSession.loaded : !view.session.loaded
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.verticalCenter
        anchors.topMargin: 24
        text: "Back to Show"
        iconName: "show"
        compact: true
        onClicked: view.showRequested()
    }

    SlideEditorShell {
        id: shell
        objectName: "slideEditorShell"
        anchors.fill: parent
        visible: view.session.loaded && !view.showsReading
        focus: true
        session: view.session
        aspect: view.aspect
        problems: view.problems
        emptyContent: view.emptyContent
        documentTabTitle: "Song"
        documentTabObjectName: "songInspectorTab"
        groupPresets: GroupLibrary.names
        // These do the same as the group's row in the Song tab.
        groupActions: ({
            rename: id => shell.withGroup(id, panel => shell.editInDocument(panel.groupField(id))),
            color: id => shell.withGroup(id, (panel, group) => panel.groupColorPickRequested(id, Theme.groupFill(group.color))),
            background: id => shell.withGroup(id, (panel, group) => panel.pickGroupBackground(group)),
            remove: id => shell.withGroup(id, (panel, group) => panel.removeGroup(id, group.label)),
        })
        function withGroup(id: string, action: var) {
            const panel = shell.documentItem as SongDocumentPanel
            const group = view.session.groups.find(g => g.id === id)
            if (panel && group)
                action(panel, group)
        }
        documentPanel: Component {
            SongDocumentPanel {
                session: view.session
                refWidth: Math.max(1, Math.round(1080 * shell.canvasAspect))
                onBackgroundPickRequested: (currentId, onChosen) => shell.pickBackground(currentId, onChosen)
                onGroupColorPickRequested: (groupId, currentColor) => {
                    colorDialog.groupId = groupId
                    colorDialog.selectedColor = currentColor
                    colorDialog.open()
                }
                onDeleteSongRequested: confirmDelete.ask(view.session.songId, view.session.title)
                onThemeRequested: view.themeRequested()
            }
        }
        onShowRequested: view.showRequested()
        onLabelSettingsRequested: view.labelSettingsRequested()
    }

    // A reading: its slides come from the Bible, so they're shown, not edited; the Reading tab
    // edits its reference, translation and layout.
    SlideEditorShell {
        id: readingShell
        objectName: "readingEditorShell"
        anchors.fill: parent
        visible: view.showsReading && view.readingSession.loaded
        session: view.readingSession
        aspect: view.aspect
        problems: view.readingSession.warnings.join("\n")
        emptyContent: view.emptyContent
        documentTabTitle: "Reading"
        documentTabObjectName: "readingInspectorTab"
        documentPanel: Component {
            PassageDocumentPanel {
                session: view.readingSession
            }
        }
        onShowRequested: view.showRequested()
    }
}
