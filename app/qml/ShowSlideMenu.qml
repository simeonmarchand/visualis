pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Show mode's right-click menu on a slide (#514), with ProPresenter's items in its order. Its items
// edit the slide the song session has selected, so Undo in Edit reverts every item. The view that
// opens it selects the slide first. Every item is disabled when the session doesn't hold that slide
// alone, which happens for a slide that isn't a song slide or a selection the session refused. The
// items that come with later issues aren't listed: Themes (#531), Hot Key (#532), Go to Next Timer (#377), Add Action (#428) and Label (#405). Edit's own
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
    // The tile or row that was right-clicked, which Quick Edit opens over.
    property Item source: null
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
    // Whether Paste would change what's on air: after an earlier slide of the live slide's group, the
    // pasted slide renumbers it (#530).
    readonly property bool pasteChangesAir: LiveState.slideKey !== ""
        && LiveState.insertingAfterChangesAir(songId, slideKey)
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
        root.source = slide.source ?? null
        menu.popup()
    }

    VMenu {
        id: menu
        objectName: "showSlideMenu"
        minimumWidth: 200

        // Edits the slide's text over its tile without leaving Show mode (#530). On the live slide the
        // new text goes on air at once, as an edit in Edit does.
        VMenuItem {
            objectName: "showSlideMenuQuickEdit"
            text: "Quick Edit"
            enabled: root.ready
            onTriggered: quickEdit.openFor(root.songId, root.slideKey, root.source)
        }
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
        // The slide clipboard (#530) is the session's, so a slide copied here pastes into any song.
        VMenuItem {
            objectName: "showSlideMenuCut"
            text: "Cut"
            enabled: root.ready && !root.removalChangesAir
            toolTip: root.removeTip
            onTriggered: cutDialog.open()
        }
        VMenuItem {
            objectName: "showSlideMenuCopy"
            text: "Copy"
            enabled: root.ready
            onTriggered: root.session.copySlide(root.slideKey)
        }
        VMenuItem {
            objectName: "showSlideMenuPaste"
            text: "Paste"
            enabled: root.ready && root.session.hasCopiedSlide && !root.pasteChangesAir
            toolTip: root.pasteChangesAir ? "Pasting here would change the slide that's on screen now." : ""
            onTriggered: {
                if (!root.pasteChangesAir)
                    root.session.pasteSlide(root.slideKey)
            }
        }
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

    DeleteConfirm {
        id: cutDialog
        objectName: "showSlideCutDialog"
        title: "Cut this slide?"
        message: "It's removed from \"" + root.session.title + "\" in every service that uses the song. Paste puts it back, and so does Undo in Edit."
        acceptText: "Cut"
        onAccepted: {
            if (root.ready && !root.removalChangesAir)
                root.session.cutSlide(root.slideKey)
        }
    }

    // Quick Edit's editor (#530): the slide's text in a box over its tile. Done or Command-Return saves
    // it through setSlideText. Escape and Cancel drop the typing. A click outside doesn't close it, so
    // typing is only dropped when the operator chooses to drop it, and a save that fails keeps it open.
    Popup {
        id: quickEdit
        objectName: "showSlideQuickEdit"

        property string songId: ""
        property string slideKey: ""
        property string failure: ""

        function openFor(songId: string, slideKey: string, source: Item) {
            quickEdit.songId = songId
            quickEdit.slideKey = slideKey
            quickEdit.failure = ""
            quickText.text = root.session.slideText(slideKey)
            const area = Overlay.overlay
            const margin = Theme.md
            quickEdit.width = Math.min(Math.max(source ? source.width : 0, 320), area.width - 2 * margin)
            const at = source ? source.mapToItem(area, 0, 0) : Qt.point((area.width - quickEdit.width) / 2, area.height / 3)
            quickEdit.x = Math.max(margin, Math.min(at.x, area.width - quickEdit.width - margin))
            quickEdit.y = Math.max(margin, Math.min(at.y, area.height - quickEdit.implicitHeight - margin))
            quickEdit.open()
        }

        function save() {
            // The session may have opened another song, whose slide the key would name.
            if (root.session.songId === quickEdit.songId && root.session.setSlideText(quickEdit.slideKey, quickText.text))
                quickEdit.close()
            else
                quickEdit.failure = root.session.error !== "" ? root.session.error : "Couldn't save the text."
        }

        parent: Overlay.overlay
        modal: true
        closePolicy: Popup.CloseOnEscape
        padding: Theme.sm
        onOpened: quickText.forceActiveFocus()

        CountsAsOpen { open: quickEdit.visible }

        Overlay.modal: Rectangle {
            color: Theme.scrim
        }

        background: Rectangle {
            radius: Theme.radiusLg
            color: Theme.bgElevated
            border.width: 1
            border.color: Theme.borderDefault
        }

        contentItem: ColumnLayout {
            spacing: Theme.sm

            ScrollView {
                Layout.fillWidth: true
                Layout.preferredHeight: 140
                clip: true
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: VScrollBar {}

                TextArea {
                    id: quickText
                    objectName: "showSlideQuickEditText"
                    font: Theme.fontBody
                    color: Theme.textPrimary
                    selectionColor: Theme.accentMuted
                    selectedTextColor: Theme.textPrimary
                    selectByMouse: true
                    wrapMode: TextArea.Wrap
                    Keys.onPressed: event => {
                        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                && (event.modifiers & Qt.ControlModifier)) {
                            event.accepted = true
                            quickEdit.save()
                        }
                    }
                    background: Rectangle {
                        radius: Theme.radiusSm
                        color: Theme.bgPanel
                        border.width: quickText.activeFocus ? 1.5 : 1
                        border.color: quickText.activeFocus ? Theme.accent : Theme.borderDefault
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: quickEdit.failure !== ""
                text: quickEdit.failure
                font: Theme.fontCaption
                color: Theme.danger
                wrapMode: Text.WordWrap
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                VButton {
                    text: "Cancel"
                    variant: "secondary"
                    compact: true
                    onClicked: quickEdit.close()
                }
                VButton {
                    objectName: "showSlideQuickEditDone"
                    text: "Done"
                    compact: true
                    onClicked: quickEdit.save()
                }
            }
        }
    }
}
