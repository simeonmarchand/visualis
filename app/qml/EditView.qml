pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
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

    readonly property bool dialogOpen: confirmDelete.visible || colorDialog.visible || shell.dialogOpen
                                       || readingShell.dialogOpen

    // Main calls this on leaving what Edit shows: another mode or item, or quitting.
    function commitPending() {
        if (showsReading) {
            readingShell.commitPending()
            view.readingSession.leavingDocument()   // the Reading tab drops a live reading's typing, reported
        } else {
            shell.commitPending()
        }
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
                color: Theme.danger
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
        groupPresets: ["Verse 1", "Verse 2", "Pre-Chorus", "Chorus", "Bridge", "Tag", "Vamp", "Ending", "Intro", "Outro"]
        documentPanel: Component {
            SongDocumentPanel {
                session: view.session
                refWidth: Math.max(1, Math.round(1080 * view.aspect))
                onBackgroundPickRequested: (currentId, onChosen) => shell.pickBackground(currentId, onChosen)
                onGroupColorPickRequested: (groupId, currentColor) => {
                    colorDialog.groupId = groupId
                    colorDialog.selectedColor = currentColor
                    colorDialog.open()
                }
                onDeleteSongRequested: confirmDelete.open()
                onThemeRequested: view.themeRequested()
            }
        }
        onShowRequested: view.showRequested()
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
