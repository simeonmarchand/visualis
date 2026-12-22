pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Show mode's right-click menu on a slide (#514), with ProPresenter's items in its order. Its items
// edit the slide the song session has selected, so Undo in Edit reverts every item. The view that
// opens it selects the slide first. Every item is disabled when the session doesn't hold that slide
// alone, which happens for a slide that isn't a song slide or a selection the session refused. The
// items that come with later issues aren't listed: Go to Next Timer (#377), Add Action (#428) and
// Label (#405). Edit's own slide menu is SlideStrip's slideContextMenu.
Item {
    id: root

    // Edit's song session.
    required property SongEditor session

    signal editRequested(string songId)

    property string songId: ""
    property string slideKey: ""
    property string groupId: ""
    property string slideText: ""
    // Whether the view's selection of this slide worked. A refused one can leave the same key
    // selected in an open song that differs from the stored one the tile shows.
    property bool selected: false
    // Why the session refused the slide, or "". A refusal with no error means the tile was out of date,
    // which happens when a held edit saves just as the slide is chosen (#560).
    property string refusal: ""
    // The groups the service item shows. Group can move the slide into any of them. A group with no
    // slides isn't in this list, so Group offers that group only in Edit.
    property var shownGroups: []
    // Whether the service item has its own background, which shows over the slide's.
    property bool itemBackground: false
    // The tile or row that was right-clicked. Quick Edit opens over it.
    property Item source: null
    // Whether the session holds the slide alone, so the items act on it.
    readonly property bool ready: selected && slideKey !== "" && session.songId === songId
        && session.selectedKeys.length === 1 && session.selectedKeys[0] === slideKey
    // Whether the slide is on air now, from this item, another item or service, or the library.
    // Disable and Delete would take it off the screen, so they're off for it (#514). Reading
    // LiveState.slideKey first makes the binding follow LiveState's changes.
    readonly property bool live: LiveState.slideKey !== "" && LiveState.isOnAir(songId, slideKey)
    // Whether Delete, Cut and Group would change what's on air: the slide on air, or an earlier one in
    // its group, which renumbers it.
    readonly property bool removalChangesAir: !AirGuard.allows("cut", songId, slideKey)
    readonly property string removeTip: live ? "This slide is on screen now."
        : removalChangesAir ? "Removing it would change the slide that's on screen now." : ""
    // Whether Paste would change what's on air (#530). A slide pasted after an earlier slide of the
    // live slide's group renumbers the live slide.
    readonly property bool pasteChangesAir: !AirGuard.allows("paste", songId, slideKey)
    readonly property bool canRemove: ready && !removalChangesAir
    readonly property bool canInsert: ready && !pasteChangesAir
    // The start of the Delete and Cut messages. It names the slide by its first line, because a key can
    // open them when no menu is open over the slide (#557).
    readonly property string firstLine: root.slideText.trim().split("\n")[0]
    readonly property string messageStart: firstLine !== "" ? "\"" + firstLine + "\" is" : "It's"
    readonly property var ownGroup: ready ? session.groups.find(g => g.id === groupId) : undefined

    // Saves Quick Edit's typing, for ShowView's commitPending.
    function commitPending() {
        quickEdit.commitPending()
    }

    // `slide` has the properties above, from songId to itemBackground. Its ids are "" for a slide
    // that isn't a song slide.
    // The right-clicked slide becomes the one the keys act on, if the session took it (#560).
    function openFor(slide: var) {
        root.show(slide)
        if (root.selected)
            root.pick(root.slideKey)   // after show: opening its song in the session clears the pick
        menu.popup()
    }

    // Handles the Delete key on a slide (#557), with the menu's own checks and confirmation. `slide`
    // is the same as for openFor.
    function askDelete(slide: var) {
        root.show(slide)
        if (root.refusal !== "")
            refusedDialog.show("Couldn't delete the slide")
        else if (root.canRemove)
            deleteDialog.open()
    }

    // Likewise runs the Edit menu's "cut", "copy", "paste" or "duplicate" on a slide (#558). The slide
    // stays picked, even though opening its song in the session clears the pick.
    function run(command: string, slide: var) {
        root.show(slide)
        if (root.refusal !== "")
            refusedDialog.show("Couldn't " + command + " the slide")
        if (!root.ready)
            return
        root.pick(root.slideKey)
        if (command === "cut" && root.canRemove)
            cutDialog.open()
        else if (command === "copy")
            root.session.copySlide(root.slideKey)
        else if (command === "paste" && root.canInsert && root.session.hasCopiedSlide)
            root.paste()
        else if (command === "duplicate" && root.canInsert)
            root.showInserted(root.session.duplicateSlide(root.slideKey), "Couldn't duplicate the slide")
    }

    function paste() {
        root.showInserted(root.session.pasteSlide(root.slideKey), "Couldn't paste the slide")
    }

    // Picks the new slide `key`, so a repeated Paste or Duplicate goes after it. `key` is "" if the
    // session refused the slide. While a busy library holds the save, Show still lists the stored song,
    // where `key` names another slide, so nothing is picked.
    function showInserted(key: string, refusal: string) {
        if (key === "")
            refusedDialog.show(refusal)
        else if (root.session.error === "")
            root.pick(key)
    }

    function pick(key: string) {
        DeleteKey.pickKey(SlidePicks.inShow(root.songId, key), root)
    }

    function show(slide: var) {
        root.songId = slide.songId
        root.slideKey = slide.slideKey
        root.groupId = slide.groupId
        root.slideText = slide.text
        root.selected = slide.selected
        root.refusal = slide.selected || slide.slideKey === "" ? ""
            : root.session.error !== "" ? root.session.error : "The song's slides just changed. Select the slide again."
        root.shownGroups = slide.shownGroups
        root.itemBackground = slide.itemBackground
        root.source = slide.source
    }

    VMenu {
        id: menu
        objectName: "showSlideMenu"
        minimumWidth: 200
        maximumWidth: 520   // fits the busy library's message

        // Every item below is disabled then.
        VMenuItem {
            objectName: "showSlideMenuRefusal"
            text: root.refusal
            visible: root.refusal !== ""
            height: visible ? implicitHeight : 0
            enabled: false
        }
        // Edits the slide's text in a box over its tile, without leaving Show mode (#530). On the live
        // slide of a service, the new text goes on air at once, as it does for an edit made in Edit.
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
        // Show mode lists disabled slides, dimmed (#533). This item enables a disabled slide and
        // disables an enabled one.
        VMenuItem {
            objectName: "showSlideMenuDisable"
            text: root.session.slideEnabled || !root.ready ? "Disable" : "Enable"
            enabled: root.ready && !root.live
            toolTip: root.live ? root.removeTip : ""
            onTriggered: root.session.setSlideEnabled(!root.session.slideEnabled)
        }
        VMenuSeparator {}
        // Sets the slide's own template (#531) for the song in every service. It takes precedence
        // over the item's template.
        // Like Transitions, it works on the slide that's on air. That slide stays on screen and
        // re-renders, as it does after a style change in Edit.
        TemplateChoiceMenu {
            objectName: "showSlideMenuThemes"
            title: "Themes"
            enabled: root.ready
            chosen: root.ready ? root.session.slideTemplateId : ""
            ownText: "The item's template"
            ownObjectName: "showSlideMenuThemeOwn"
            entryObjectNamePrefix: "showSlideMenuTheme_"
            templates: TemplateLibrary.entries.filter(t => t.kind === "lyrics")
            onChose: templateId => root.session.setSlideTemplate(templateId)
        }
        VMenuItem {
            objectName: "showSlideMenuTransitions"
            text: "Transitions…"
            enabled: root.ready
            onTriggered: transitionDialog.open()
        }
        VMenuItem {
            objectName: "showSlideMenuHotKey"
            text: "Hot Key…"
            enabled: root.ready
            onTriggered: hotKeyDialog.open()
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
        // The slide clipboard belongs to the session (#530), so a slide copied here can be pasted
        // into any song.
        VMenuItem {
            objectName: "showSlideMenuCut"
            text: "Cut"
            shortcutText: "\u2318X"
            enabled: root.canRemove
            toolTip: root.removeTip
            onTriggered: cutDialog.open()
        }
        VMenuItem {
            objectName: "showSlideMenuCopy"
            text: "Copy"
            shortcutText: "\u2318C"
            enabled: root.ready
            onTriggered: root.session.copySlide(root.slideKey)
        }
        VMenuItem {
            objectName: "showSlideMenuPaste"
            text: "Paste"
            shortcutText: "\u2318V"
            enabled: root.canInsert && root.session.hasCopiedSlide
            toolTip: root.pasteChangesAir ? "Pasting here would change the slide that's on screen now." : ""
            onTriggered: root.paste()
        }
        VMenuItem {
            objectName: "showSlideMenuDelete"
            text: "Delete"
            shortcutText: "\u232B"
            enabled: root.canRemove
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

    // A key that takes the slide live in Show (#532). It's a row of the mapping profile this computer
    // uses, so Settings > Mappings lists it with the other keys.
    VDialog {
        id: hotKeyDialog
        objectName: "showSlideHotKeyDialog"
        title: "Hot key"
        preferredWidth: 380

        // Reading keyRows first makes the binding re-evaluate when the profile changes.
        readonly property string key: InputMappings.keyRows.length >= 0 && root.slideKey !== ""
            ? InputMappings.slideHotKey(root.songId, root.slideKey) : ""
        property string refusal: ""

        function set(key: string) {
            refusal = InputMappings.setSlideHotKey(root.songId, root.slideKey, key) ? "" : InputMappings.report
        }

        onOpened: refusal = ""

        contentItem: ColumnLayout {
            spacing: Theme.sm

            Label {
                Layout.fillWidth: true
                text: "In Show, when this song is live or in the service being run, this key takes the slide live. It's kept in the mapping profile \""
                    + InputMappings.profileNames[InputMappings.activeIndex] + "\" with the other keys, in Settings > Mappings."
                font: Theme.fontBody
                color: Theme.textSecondary
                wrapMode: Text.WordWrap
            }
            KeyCaptureButton {
                objectName: "slideHotKeyCapture"
                Layout.preferredWidth: 150
                key: hotKeyDialog.key
                onCaptured: key => hotKeyDialog.set(key)
            }
            Label {
                objectName: "slideHotKeyRefusal"
                Layout.fillWidth: true
                visible: text !== ""
                text: hotKeyDialog.refusal
                font: Theme.fontBody
                color: Theme.danger
                wrapMode: Text.WordWrap
            }
        }

        footer: VDialogFooter {
            VButton {
                objectName: "slideHotKeyRemove"
                text: "Remove Key"
                enabled: hotKeyDialog.key !== ""
                onClicked: hotKeyDialog.set("")
            }
            Item { Layout.fillWidth: true }
            VButton {
                text: "Done"
                onClicked: hotKeyDialog.close()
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
        message: root.messageStart + " deleted from \"" + root.session.title + "\" in every service that uses the song. Undo in Edit brings it back."
        onAccepted: {
            if (root.canRemove)
                root.session.removeSlide(root.slideKey)
        }
    }

    DeleteConfirm {
        id: cutDialog
        objectName: "showSlideCutDialog"
        title: "Cut this slide?"
        message: root.messageStart + " removed from \"" + root.session.title + "\" in every service that uses the song. Paste puts it after the slide you select, and Undo in Edit puts it back."
        acceptText: "Cut"
        onAccepted: {
            if (root.canRemove && !root.session.cutSlide(root.slideKey))
                refusedDialog.show("Couldn't cut the slide")
        }
    }

    // Why the session refused a Paste or Cut, such as a song over its size limit or a refused save.
    VDialog {
        id: refusedDialog
        objectName: "showSlideRefusedDialog"
        iconName: "alert-triangle"
        iconColor: Theme.danger
        preferredWidth: 380

        function show(title: string) {
            refusedDialog.title = title
            refusedText.text = root.refusal !== "" ? root.refusal
                : root.session.error !== "" ? root.session.error : "The song didn't change."
            refusedDialog.open()
        }

        contentItem: Label {
            id: refusedText
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }

        footer: VDialogFooter {
            Item { Layout.fillWidth: true }
            VButton {
                text: "OK"
                onClicked: refusedDialog.close()
            }
        }
    }

    QuickEditPopup {
        id: quickEdit
        session: root.session
    }
}
