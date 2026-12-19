pragma ComponentBehavior: Bound
import QtQuick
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
    // Whether the view's selection of this slide worked. A refused one can leave the same key
    // selected in an open song that differs from the stored one the tile shows.
    property bool selected: false
    // The groups the service item shows, which Group may move the slide to. A group whose slides are
    // all disabled, or that has none, isn't among them, so Group offers it only in Edit.
    property var shownGroups: []
    // Whether the service item has its own background, which shows over the slide's.
    property bool itemBackground: false
    // Whether the session holds the slide alone, so the items act on it.
    readonly property bool ready: selected && slideKey !== "" && session.songId === songId
        && session.selectedKeys.length === 1 && session.selectedKeys[0] === slideKey
    // Whether the slide is on air now, from this item, another item or service, or the library.
    // Disable and Delete would take it off the screen, so they're off for it (#514). Reading
    // LiveState.slideKey first makes the binding follow LiveState's changes.
    readonly property bool live: LiveState.slideKey !== "" && LiveState.isOnAir(songId, slideKey)
    // Whether Delete and Group would change what's on air: the slide on air, or an earlier one in
    // its group, which renumbers it.
    readonly property bool removalChangesAir: LiveState.slideKey !== ""
        && LiveState.removingChangesAir(songId, slideKey)
    readonly property string removeTip: live ? "This slide is on screen now."
        : removalChangesAir ? "Removing it would change the slide that's on screen now." : ""
    readonly property var ownGroup: ready ? session.groups.find(g => g.id === groupId) : undefined

    // `slide` has the properties above, from songId to itemBackground. Its ids are "" for a slide
    // that isn't a song slide.
    function openFor(slide: var) {
        root.songId = slide.songId
        root.slideKey = slide.slideKey
        root.groupId = slide.groupId
        root.selected = slide.selected
        root.shownGroups = slide.shownGroups
        root.itemBackground = slide.itemBackground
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
            enabled: root.ready && !root.live
            toolTip: root.live ? root.removeTip : ""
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
            enabled: root.ready && !root.itemBackground
            toolTip: root.itemBackground ? "This item has its own background, which shows over the slide's. Change it with Background… in the item's menu in the service list." : ""
            onTriggered: backgroundPicker.pick(root.session.slideBackgroundId,
                                               id => root.session.setSlideBackground(id))
        }
        VMenuSeparator {}
        VMenu {
            id: groupMenu
            objectName: "showSlideMenuGroup"
            title: "Group"
            // Moving a group's only slide would delete the group from the song.
            enabled: root.ownGroup !== undefined && root.ownGroup.slideCount > 1 && !root.removalChangesAir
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
                    // In a group the item doesn't show, the slide would drop out of this item.
                    enabled: chosen || root.shownGroups.includes(modelData.id)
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
            enabled: root.ready && !root.removalChangesAir
            toolTip: root.removeTip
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
            if (root.ready && !root.removalChangesAir)
                root.session.removeSlide(root.slideKey)
        }
    }
}
