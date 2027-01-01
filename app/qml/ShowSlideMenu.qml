pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Show mode's right-click menu on a slide (#514), with ProPresenter's items in its order. It also opens
// for several slides selected with ⌘A or ⌘-click (#567). Then only the items that make one choice for all
// the slides are enabled. Two items aren't listed yet, because later issues add them. They are Go to
// Next Timer (#377) and Add Action (#428). Edit's own slide menu is SlideStrip's slideContextMenu.
// The song session holds one song. The items change slides of one song through the session, so Undo in
// Edit reverts every item. The view that opens the menu selects the slides in the session first. For
// slides of several songs, the menu asks first and SongLibrary makes the change. For one song, every item
// is disabled unless the session holds exactly those slides. It doesn't hold them if it refused the selection.
// Time on Screen (#602) and Run Macro (#604) change the service item, not the song. A slide that isn't a song slide
// has those two and what its item's menu offers for its look, and none of the song's items (#570).
Item {
    id: root

    // Edit's song session.
    required property SongEditor session
    required property ItemActions actions

    signal editRequested(string songId)
    signal readingEditRequested(string itemId)
    signal labelSettingsRequested()   // the list of slide labels in Settings

    // The slides the items act on, as a list of slide keys per song id, the way ShowSelection.keysBySong()
    // gives them. It's {} for a slide that isn't a song slide.
    property var slides: ({})
    readonly property var songIds: Object.keys(slides)
    readonly property int count: songIds.reduce((sum, id) => sum + slides[id].length, 0)
    readonly property bool severalSongs: songIds.length > 1
    // The slide's key if there's only one slide, else "".
    readonly property string songId: count === 1 ? songIds[0] : ""
    readonly property string slideKey: count === 1 ? slides[songId]?.[0] ?? "" : ""
    // These describe that slide.
    property string groupId: ""
    property string slideText: ""
    // The groups the service item shows. Group can move the slide into any of them. A group with no
    // slides isn't in this list, so Group offers that group only in Edit.
    property var shownGroups: []
    // The tile or row that was right-clicked. Quick Edit opens over it.
    property Item source: null
    // The slides that Time on Screen (#602) and Run Macro (#604) change, from ShowView.itemSlides(). It's null
    // for slides that aren't in a service. The two commands don't use the session, so they also work for a slide
    // that isn't a song slide.
    property var itemSlides: null
    // Whether Time on Screen and Run Macro can change the slides. The slides must all be in one item. After a
    // refusal, the slide's key can name another slide, either now or once a held edit is saved.
    readonly property bool itemReady: refusal === "" && (itemSlides?.keys.length ?? 0) > 0
    readonly property bool songSlides: count > 0
    // The service item of a slide that isn't a song slide, as ServiceList.items had it when the menu opened, or null.
    // The slide has no settings of its own, so the menu offers its item's.
    readonly property var item: songSlides ? null : itemSlides?.item ?? null
    readonly property string itemServiceId: itemSlides?.serviceId ?? ""
    // Why the session refused to select the slides, or "". After a refusal, the same key can still be
    // selected in an open song that differs from the stored song the tile shows.
    property string refusal: ""
    // Whether the service item has its own background, which shows instead of the slides' backgrounds.
    property bool itemBackground: false
    // Whether the items can act on the slides. They can if the session holds exactly those slides, or if
    // the slides are in several songs.
    readonly property bool targetReady: refusal === "" && (severalSongs || (songIds.length === 1
        && session.songId === songIds[0] && session.selectedKeys.join() === slides[songIds[0]]?.join()))
    // The same, for the items that act on one slide.
    readonly property bool ready: targetReady && count === 1
    // The slides' SlideSettings. For slides in the session, they update with its edits. For slides of
    // several songs, they stay as they were when the menu opened.
    property var storedSettings: ({})
    // SongLibrary.slidesAsSeen for slides of several songs when the menu opened.
    property var slidesAsSeen: ({})
    readonly property var settings: !targetReady ? ({}) : severalSongs ? storedSettings : session.slideSettings
    readonly property string countText: count + " slides" + (severalSongs ? " in " + songIds.length + " songs" : "")
    // Whether one of the slides is on air now, from this item, another item or service, or the library.
    // Disable and Delete would take that slide off the screen, so they're disabled then (#514).
    readonly property bool live: AirGuard.onAir.disabling(slides)
    readonly property string liveTip: count > 1 ? "One of these slides is live now." : "This slide is live now."
    // Whether Delete, Cut and Group would change what's on air: the slide on air, or an earlier one in
    // its group, which renumbers it.
    readonly property bool removalChangesAir: AirGuard.onAir.removing(songId, slideKey)
    readonly property string removeTip: live ? liveTip
        : removalChangesAir ? "Removing it would change the slide that's live now." : ""
    // Whether Paste would change what's on air (#530). A slide pasted after an earlier slide of the
    // live slide's group renumbers the live slide.
    readonly property bool pasteChangesAir: AirGuard.onAir.insertingAfter(songId, slideKey)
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

    // The open menu is about several slides, so each of them is marked.
    readonly property bool openForSelection: menu.visible && count > 1

    // Sets the menu up for `target` and returns it, for a MenuTarget. `target` has `slides`, `refusal` and `itemBackground` as above. For one
    // slide it also has `groupId`, `text`, `shownGroups` and `source`.
    // If the session selected the one right-clicked slide, the keys now act on that slide (#560).
    function menuFor(target: var): VMenu {
        root.show(target)
        if (root.count === 1 && root.refusal === "")
            root.pick(root.slideKey)   // after show: opening its song in the session clears the pick
        return menu
    }

    // Makes `change`, a SlideChange, to the slides. For several songs it asks first. `question` is the
    // start of the question, such as "Change the theme of".
    function change(question: string, change: var) {
        if (root.severalSongs)
            severalDialog.ask(question, change)
        else if (root.targetReady)
            root.session.changeSlides(change)
    }

    // Handles the Delete key on a slide (#557), with the menu's own checks and confirmation. `slide`
    // is the same as for menuFor.
    function askDelete(slide: var) {
        root.show(slide)
        if (root.refusal !== "")
            refusedDialog.show("Couldn't delete the slide", root.refusal)
        else if (root.canRemove)
            deleteDialog.open()
    }

    // Likewise runs the Edit menu's "cut", "copy", "paste" or "duplicate" on a slide (#558). The slide
    // stays picked, even though opening its song in the session clears the pick.
    function run(command: string, slide: var) {
        root.show(slide)
        if (root.refusal !== "") {
            refusedDialog.show("Couldn't " + command + " the slide", root.refusal)
            return
        }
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
            refusedDialog.show(refusal, root.session.error)
        else if (root.session.error === "")
            root.pick(key)
    }

    function pick(key: string) {
        DeleteKey.pickKey(SlidePicks.inShow(root.songId, key), root)
    }

    function show(target: var) {
        root.slides = target.slides
        root.groupId = target.groupId ?? ""
        root.slideText = target.text ?? ""
        root.refusal = target.refusal
        root.shownGroups = target.shownGroups ?? []
        root.itemBackground = target.itemBackground
        root.itemSlides = target.itemSlides ?? null
        root.source = target.source ?? null
        root.storedSettings = root.severalSongs ? SongLibrary.slideSettings(target.slides) : ({})
        root.slidesAsSeen = root.severalSongs ? SongLibrary.slidesAsSeen(target.slides) : ({})
    }

    VMenu {
        id: menu
        objectName: "showSlideMenu"
        minimumWidth: 200

        // Every item below is disabled then.
        VMenuItem {
            objectName: "showSlideMenuRefusal"
            text: root.refusal
            toolTip: root.refusal   // in full, if the menu is too narrow for it
            offered: root.refusal !== ""
            enabled: false
        }
        VMenuItem {
            objectName: "showSlideMenuCount"
            text: root.countText
            offered: root.count > 1
            enabled: false
        }
        // Edits the slide's text in a box over its tile, without leaving Show mode (#530). On the live
        // slide of a service, the new text goes on air at once, as it does for an edit made in Edit.
        VMenuItem {
            objectName: "showSlideMenuQuickEdit"
            offered: root.songSlides
            text: "Quick Edit"
            enabled: root.ready
            onTriggered: quickEdit.openFor(root.songId, root.slideKey, root.source)
        }
        VMenuItem {
            objectName: "showSlideMenuEdit"
            offered: root.songSlides
            text: "Edit Slide"
            enabled: root.ready
            onTriggered: root.editRequested(root.songId)
        }
        VMenuItem {
            objectName: "slideItemEdit"
            text: "Edit…"
            offered: root.item?.kind === "scripture" || (root.item?.songId ?? "") !== ""
            onTriggered: {
                if (root.item.kind === "scripture")
                    root.readingEditRequested(root.item.id)
                else
                    root.editRequested(root.item.songId)
            }
        }
        VMenuItem {
            objectName: "slideItemEditText"
            text: "Edit text…"
            offered: root.item?.kind === "text"
            onTriggered: root.actions.editText(root.itemServiceId, root.item)
        }
        VMenuSeparator {}
        ItemTemplateMenu {
            objectName: "slideItemTemplateMenu"
            offered: root.item !== null && !["media", "presentation"].includes(root.item.kind)
            serviceId: root.itemServiceId
            item: root.item
            noneObjectName: "slideItemTemplateOwn"
            entryObjectNamePrefix: "slideItemTemplate_"
        }
        ItemReferenceMenu {
            objectName: "slideItemReferenceMenu"
            serviceId: root.itemServiceId
            item: root.item
            noneObjectName: "slideItemReferenceOwn"
            entryObjectNamePrefix: "slideItemReference_"
        }
        VMenuItem {
            objectName: "slideItemBackground"
            text: "Background…"
            offered: root.item?.canHaveBackground ?? false
            onTriggered: root.actions.pickBackground(root.itemServiceId, root.item)
        }
        VMenuItem {
            objectName: "slideItemMedia"
            text: "Choose media…"
            offered: root.item?.canTakeMedia ?? false
            onTriggered: root.actions.pickMedia(root.itemServiceId, root.item)
        }
        VMenuItem {
            objectName: "slideItemTimer"
            text: "Slide timer…"
            offered: root.item !== null
            onTriggered: root.actions.askSlideTimer(root.itemServiceId, root.item)
        }
        VMenuSeparator {}
        // Show mode lists disabled slides, dimmed (#533). This item enables a disabled slide and
        // disables an enabled one.
        VMenuItem {
            objectName: "showSlideMenuDisable"
            offered: root.songSlides
            // For several slides, it disables them all if any is enabled.
            readonly property bool enables: root.settings.enabled === false && !root.settings.enabledMixed
            text: enables ? "Enable" : "Disable"
            enabled: root.targetReady && !root.live
            toolTip: root.live ? root.liveTip : ""
            onTriggered: root.change(text, { enabled: enables })
        }
        VMenuSeparator {}
        // Sets the slide's own template (#531) for the song in every service. It takes precedence
        // over the item's template.
        // Like Transitions, it works on the slide that's on air. That slide stays on screen and
        // re-renders, as it does after a style change in Edit.
        TemplateChoiceMenu {
            objectName: "showSlideMenuThemes"
            offered: root.songSlides
            title: "Themes"
            enabled: root.targetReady
            chosen: root.settings.templateId ?? ""
            mixed: root.settings.templateMixed === true
            noneText: "The item's template"
            noneObjectName: "showSlideMenuThemeOwn"
            entryObjectNamePrefix: "showSlideMenuTheme_"
            entries: TemplateLibrary.entries.filter(t => t.kind === "lyrics")
            onChose: templateId => root.change("Change the theme of", { template: templateId })
        }
        VMenuItem {
            objectName: "showSlideMenuTransitions"
            offered: root.songSlides
            text: "Transitions…"
            enabled: root.targetReady
            onTriggered: transitionDialog.open()
        }
        VMenuItem {
            objectName: "showSlideMenuTime"
            text: "Time on Screen…"
            offered: root.itemSlides !== null
            enabled: root.itemReady && root.itemSlides.item.advanceSeconds > 0
            toolTip: root.itemSlides === null || root.refusal !== "" || enabled ? ""
                : root.itemReady ? "This item has no slide timer. Set one first with Slide timer… in the item's menu in the service list."
                : "The selected slides aren't all in this item."
            onTriggered: timeDialog.openFor(root.itemSlides)
        }
        SlideMacroMenu {
            objectName: "showSlideMenuMacro"
            enabled: root.itemReady
            target: root.itemSlides
        }
        VMenuItem {
            objectName: "showSlideMenuHotKey"
            offered: root.songSlides
            text: "Hot Key…"
            enabled: root.ready
            onTriggered: hotKeyDialog.open()
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "showSlideMenuMedia"
            offered: root.songSlides
            text: "Add Media Action…"
            enabled: root.targetReady && !root.itemBackground
            toolTip: root.itemBackground ? "This item has its own background, which shows over the slide's. Change it with Background… in the item's menu in the service list." : ""
            onTriggered: backgroundPicker.pick(root.settings.backgroundId,
                                               id => root.change("Change the background of", { background: id }),
                                               root.settings.backgroundMixed === true)
        }
        VMenuSeparator {}
        VMenu {
            id: groupMenu
            objectName: "showSlideMenuGroup"
            offered: root.songSlides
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
        // The slides' label, which only the operator sees (#405). It never changes what's on air, so the
        // submenu is also enabled for the live slide.
        SlideLabelMenu {
            objectName: "showSlideMenuLabel"
            offered: root.songSlides
            enabled: root.targetReady
            settings: root.settings
            onChose: slideLabel => root.change("Change the label of", { label: slideLabel })
            onEditLabelsRequested: root.labelSettingsRequested()
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "showSlideMenuCopyStyle"
            offered: root.songSlides
            text: "Copy Text Style"
            enabled: root.ready
            onTriggered: root.session.copySlideStyle(root.slideKey)
        }
        VMenuItem {
            objectName: "showSlideMenuPasteStyle"
            offered: root.songSlides
            text: "Paste Text Style"
            enabled: root.targetReady && !root.severalSongs && root.session.hasCopiedStyle
            onTriggered: {
                if (!root.session.pasteSlideStyle() && root.count > 1)
                    refusedDialog.show("Couldn't paste the text style", root.session.warnings.join("\n"))
            }
        }
        VMenuSeparator {}
        // The slide clipboard belongs to the session (#530), so a slide copied here can be pasted
        // into any song.
        VMenuItem {
            objectName: "showSlideMenuCut"
            offered: root.songSlides
            text: "Cut"
            shortcutText: "\u2318X"
            enabled: root.canRemove
            toolTip: root.removeTip
            onTriggered: cutDialog.open()
        }
        VMenuItem {
            objectName: "showSlideMenuCopy"
            offered: root.songSlides
            text: "Copy"
            shortcutText: "\u2318C"
            enabled: root.ready
            onTriggered: root.session.copySlide(root.slideKey)
        }
        VMenuItem {
            objectName: "showSlideMenuPaste"
            offered: root.songSlides
            text: "Paste"
            shortcutText: "\u2318V"
            enabled: root.canInsert && root.session.hasCopiedSlide
            toolTip: root.pasteChangesAir ? "Pasting here would change the slide that's live now." : ""
            onTriggered: root.paste()
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "showSlideMenuDelete"
            offered: root.songSlides
            text: "Delete"
            shortcutText: "\u232B"
            enabled: root.canRemove
            toolTip: root.removeTip
            onTriggered: deleteDialog.open()
        }
    }

    SlideTimeDialog { id: timeDialog }

    VDialog {
        id: transitionDialog
        objectName: "showSlideTransitionDialog"
        title: "Slide transition"
        iconName: "sparkles"
        preferredWidth: 380

        // For several songs, the edits are kept here until Done, so a drag doesn't save the songs repeatedly.
        property var draft: ({})
        readonly property bool drafted: Object.keys(draft).length > 0
        onAboutToShow: draft = ({})

        contentItem: TransitionControls {
            objectName: "showSlideMenuTransitionControls"
            label: "Text"
            maxMs: root.session.maxTransitionMs
            transition: Object.assign({}, root.settings.transition, transitionDialog.draft)
            overridden: root.settings.transitionOverridden === true || transitionDialog.drafted
            // A kind or a length chosen alone leaves the slides' other values as they are. Cut has no length.
            mixed: root.settings.transitionMixed === true && transitionDialog.draft.kind !== "cut"
                && !(transitionDialog.draft.kind !== undefined && transitionDialog.draft.ms !== undefined)
            onEdited: change => {
                if (root.severalSongs)
                    transitionDialog.draft = Object.assign({}, transitionDialog.draft, change)
                else
                    root.change("", { transition: change })
            }
            onResetRequested: {
                if (root.severalSongs)
                    transitionDialog.close()   // the question opens in its place
                root.change("Reset the transition of", { resetTransition: true })
            }
        }

        footer: VDialogFooter {
            Item { Layout.fillWidth: true }
            VButton {
                id: transitionDone
                objectName: "showSlideTransitionDone"
                text: "Done"
                onClicked: {
                    transitionDone.forceActiveFocus()   // a length still being typed counts
                    const change = { transition: transitionDialog.draft }
                    const drafted = transitionDialog.drafted
                    transitionDialog.close()
                    if (drafted)
                        root.change("Change the transition of", change)
                }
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
                refusedDialog.show("Couldn't cut the slide", root.session.error)
        }
    }

    // Asks before a change to several songs (#567), because Undo can't revert it.
    ConfirmDialog {
        id: severalDialog
        objectName: "showSlidesChangeDialog"
        iconName: "layers"
        acceptText: "Change"
        message: "It changes these songs in every service they're in, and can't be undone."

        property var change: ({})

        function ask(question: string, change: var) {
            severalDialog.title = question + " " + root.countText + "?"
            severalDialog.change = change
            severalDialog.open()
        }

        onAccepted: {
            // One of the slides can go live while the question is open.
            const reason = severalDialog.change.enabled === false && root.live
                ? root.liveTip : SongLibrary.changeSlides(root.slides, severalDialog.change, root.slidesAsSeen)
            if (reason !== "")
                refusedDialog.show("Couldn't change the slides", reason)
        }
    }

    // Why a key or menu item did nothing. Either the session refused to select the slide, or it refused
    // the Paste, Duplicate or Cut, for example because the song is over its size limit.
    VDialog {
        id: refusedDialog
        objectName: "showSlideRefusedDialog"
        iconName: "alert-triangle"
        iconColor: Theme.danger
        preferredWidth: 380

        function show(title: string, reason: string) {
            refusedDialog.title = title
            refusedText.text = reason !== "" ? reason : "The song didn't change."
            refusedDialog.open()
        }

        contentItem: Label {
            id: refusedText
            objectName: "showSlideRefusedText"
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
