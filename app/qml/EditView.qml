pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// Edit mode (#158, #177-#181): the slide editor (SlideEditorShell) on the song session, with
// the Song tab (SongDocumentPanel) as its document panel and the song's own dialogs.
SongSessionView {
    id: view
    objectName: "editView"
    padding: 0
    // A song that couldn't open says why (#182).
    emptyPrompt: session.error !== "" ? session.error + " Return to Show or press ⌘F to search."
                                      : "No song selected — return to Show or press ⌘F to search"

    property real aspect: 16 / 9
    property alias objectSelected: shell.objectSelected
    property slideContent emptyContent

    signal showRequested()
    signal themeRequested()

    readonly property bool dialogOpen: confirmDelete.visible || colorDialog.visible || shell.dialogOpen

    function commitPending() {
        shell.commitPending()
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

    SlideEditorShell {
        id: shell
        objectName: "slideEditorShell"
        anchors.fill: parent
        visible: view.session.loaded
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
}
