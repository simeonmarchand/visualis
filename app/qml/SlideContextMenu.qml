pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Show mode's right-click menu on a slide (#514), with ProPresenter's items in its order. Its items
// edit a song slide through Edit's song session. Opening the menu selects the slide there, so Undo
// in Edit reverts every item. A slide that isn't a song slide, or one the session couldn't select,
// gets the menu with its items disabled. The items that come with later issues aren't listed:
// Quick Edit, Cut, Copy and Paste (#530), Themes (#531), Hot Key (#532), Go to Next Timer (#377),
// Add Action (#428) and Label (#405).
Item {
    id: root

    // Edit's song session.
    required property SongEditor session

    // Asks for slide `slideKey` of song `songId` to be selected in the session.
    signal selectRequested(string songId, string slideKey)
    signal editRequested(string songId)

    property string songId: ""
    property string slideKey: ""
    // Whether the session holds the slide alone, so the items act on it.
    readonly property bool ready: slideKey !== "" && session.songId === songId
        && session.selectedKeys.length === 1 && session.selectedKeys[0] === slideKey
    readonly property string groupId: slideKey.split("/")[0]

    // `slideKey` is "" for a slide that isn't a song slide.
    function openFor(songId: string, slideKey: string) {
        root.songId = songId
        root.slideKey = slideKey
        if (slideKey !== "")
            root.selectRequested(songId, slideKey)
        menu.popup()
    }

    VMenu {
        id: menu
        objectName: "slideMenu"
        minimumWidth: 200

        VMenuItem {
            objectName: "slideMenuEdit"
            text: "Edit Slide"
            enabled: root.ready
            onTriggered: root.editRequested(root.songId)
        }
        VMenuSeparator {}
        // Show mode lists only enabled slides, so there's nothing here to enable. Edit can.
        VMenuItem {
            objectName: "slideMenuDisable"
            text: "Disable"
            enabled: root.ready
            onTriggered: root.session.setSlideEnabled(false)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "slideMenuTransitions"
            text: "Transitions…"
            enabled: root.ready
            onTriggered: transitionDialog.open()
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "slideMenuMedia"
            text: "Add Media Action…"
            enabled: root.ready
            onTriggered: backgroundPicker.pick(root.session.slideBackgroundId,
                                               id => root.session.setSlideBackground(id))
        }
        VMenuSeparator {}
        VMenu {
            id: groupMenu
            objectName: "slideMenuGroup"
            title: "Group"
            enabled: root.ready
            minimumWidth: 160

            Repeater {
                model: root.ready ? root.session.groups : []
                delegate: VMenuItem {
                    required property var modelData
                    objectName: "slideMenuGroup_" + modelData.label
                    text: modelData.label
                    swatch: modelData.color !== "" ? modelData.color : "transparent"
                    inChoiceList: true
                    chosen: modelData.id === root.groupId
                    // At the end of the other group, as a drop on its header in Edit puts it.
                    onTriggered: {
                        if (!chosen)
                            root.session.moveSlide(root.slideKey, modelData.id, modelData.slideCount)
                    }
                }
            }
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "slideMenuCopyStyle"
            text: "Copy Text Style"
            enabled: root.ready
            onTriggered: root.session.copySlideStyle(root.slideKey)
        }
        VMenuItem {
            objectName: "slideMenuPasteStyle"
            text: "Paste Text Style"
            enabled: root.ready && root.session.hasCopiedStyle
            onTriggered: root.session.pasteSlideStyle()
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "slideMenuDelete"
            text: "Delete"
            enabled: root.ready
            onTriggered: deleteDialog.open()
        }
    }

    VDialog {
        id: transitionDialog
        objectName: "slideTransitionDialog"
        title: "Slide transition"
        iconName: "sparkles"
        preferredWidth: 380

        contentItem: TransitionControls {
            objectName: "slideMenuTransitionControls"
            label: "Text"
            maxMs: root.session.maxTransitionMs
            transition: root.session.slideTransition
            overridden: root.session.slideTransitionOverridden
            onEdited: change => root.session.setSlideTransition(change)
            onResetRequested: root.session.resetSlideTransition()
        }

        footer: VDialogFooter {
            Item { Layout.fillWidth: true }
            VButton {
                text: "Done"
                onClicked: transitionDialog.close()
            }
        }
    }

    BackgroundPicker {
        id: backgroundPicker
        objectName: "slideMenuBackgroundPicker"
    }

    // A song slide is the song's, in every service that uses it, as in Edit.
    DeleteConfirm {
        id: deleteDialog
        objectName: "slideDeleteDialog"
        title: "Delete this slide?"
        message: "It's deleted from \"" + root.session.title + "\" in every service that uses the song. Undo in Edit brings it back."
        onAccepted: {
            if (root.ready)
                root.session.removeSlide(root.slideKey)
        }
    }
}
