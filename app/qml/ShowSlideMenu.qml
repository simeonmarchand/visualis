pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Show mode's right-click menu on a slide (#514), with ProPresenter's items in its order. Its items
// edit the slide the song session has selected, so Undo in Edit reverts every item. The view that
// opens it selects the slide first. Every item is disabled when the session doesn't hold that slide
// alone, which happens for a slide that isn't a song slide or a selection the session refused. The
// items that come with later issues aren't listed: Quick Edit, Cut, Copy and Paste (#530), Themes
// (#531), Hot Key (#532), Go to Next Timer (#377), Add Action (#428) and Label (#405). Edit's own
// slide menu is SlideStrip's slideContextMenu.
Item {
    id: root

    // Edit's song session.
    required property SongEditor session

    signal editRequested(string songId)

    property string songId: ""
    property string slideKey: ""
    property string groupId: ""
    // Whether the session holds the slide alone, so the items act on it.
    readonly property bool ready: slideKey !== "" && session.songId === songId
        && session.selectedKeys.length === 1 && session.selectedKeys[0] === slideKey

    // The keys are "" for a slide that isn't a song slide.
    function openFor(songId: string, slideKey: string, groupId: string) {
        root.songId = songId
        root.slideKey = slideKey
        root.groupId = groupId
        menu.popup()
    }

    VMenu {
        id: menu
        objectName: "showSlideMenu"
        minimumWidth: 200

        VMenuItem {
            objectName: "showSlideMenuEdit"
            text: "Edit Slide"
            enabled: root.ready
            onTriggered: root.editRequested(root.songId)
        }
        VMenuSeparator {}
        // Show mode lists only enabled slides, so there's nothing here to enable. Edit can enable slides.
        VMenuItem {
            objectName: "showSlideMenuDisable"
            text: "Disable"
            enabled: root.ready
            onTriggered: root.session.setSlideEnabled(false)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "showSlideMenuTransitions"
            text: "Transitions…"
            enabled: root.ready
            onTriggered: transitionDialog.open()
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "showSlideMenuMedia"
            text: "Add Media Action…"
            enabled: root.ready
            onTriggered: backgroundPicker.pick(root.session.slideBackgroundId,
                                               id => root.session.setSlideBackground(id))
        }
        VMenuSeparator {}
        VMenu {
            id: groupMenu
            objectName: "showSlideMenuGroup"
            title: "Group"
            enabled: root.ready
            minimumWidth: 160

            Repeater {
                model: root.ready ? root.session.groups : []
                delegate: VMenuItem {
                    required property var modelData
                    objectName: "showSlideMenuGroup_" + modelData.label
                    text: modelData.label
                    swatch: modelData.color !== "" ? modelData.color : "transparent"
                    inChoiceList: true
                    chosen: modelData.id === root.groupId
                    // At the end of the other group, where a drop on its header in Edit puts it.
                    onTriggered: {
                        if (!chosen)
                            root.session.moveSlide(root.slideKey, modelData.id, modelData.slideCount)
                    }
                }
            }
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "showSlideMenuCopyStyle"
            text: "Copy Text Style"
            enabled: root.ready
            onTriggered: root.session.copySlideStyle(root.slideKey)
        }
        VMenuItem {
            objectName: "showSlideMenuPasteStyle"
            text: "Paste Text Style"
            enabled: root.ready && root.session.hasCopiedStyle
            onTriggered: root.session.pasteSlideStyle()
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "showSlideMenuDelete"
            text: "Delete"
            enabled: root.ready
            onTriggered: deleteDialog.open()
        }
    }

    VDialog {
        id: transitionDialog
        objectName: "showSlideTransitionDialog"
        title: "Slide transition"
        iconName: "sparkles"
        preferredWidth: 380

        contentItem: TransitionControls {
            objectName: "showSlideMenuTransitionControls"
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
        objectName: "showSlideMenuBackgroundPicker"
    }

    // A song slide belongs to the song in every service that uses it, as in Edit.
    DeleteConfirm {
        id: deleteDialog
        objectName: "showSlideDeleteDialog"
        title: "Delete this slide?"
        message: "It's deleted from \"" + root.session.title + "\" in every service that uses the song. Undo in Edit brings it back."
        onAccepted: {
            if (root.ready)
                root.session.removeSlide(root.slideKey)
        }
    }
}
