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
// It also opens for the several slides selected with ⌘A or ⌘-click (#567). Only the items that make
// one choice for all of them are enabled then.
Item {
    id: root

    // Edit's song session.
    required property SongEditor session

    signal editRequested(string songId)

    property string songId: ""
    property string slideKey: ""
    property string groupId: ""
    property string slideText: ""
    // Why the session refused to select this slide, or "". After a refusal, the same key can still be
    // selected in an open song that differs from the stored song the tile shows.
    property string refusal: ""
    readonly property bool selected: slideKey !== "" && refusal === ""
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
    // The slides the menu is open for when there are several, as they were when it opened. `slides` is
    // ShowSelection::keysBySong's map, and `choices` is SongLibrary::slideChoices' for it.
    property bool several: false
    property var slides: ({})
    property int slideCount: 0
    property int songCount: 0
    property var choices: ({})
    // The session holds one song, so it changes the slides of one song, as one step for Undo in Edit.
    // SongLibrary changes those of several songs.
    readonly property bool severalSongs: several && songCount > 1
    readonly property bool severalReady: several && refusal === ""
        && (severalSongs || (slides[session.songId] !== undefined && session.selectedKeys.length === slideCount))
    readonly property bool severalLive: several && LiveState.slideKey !== ""
        && (slides[LiveState.songId] ?? []).includes(LiveState.slideKey)
    readonly property string severalLiveText: "One of these slides is on screen now."
    readonly property string severalText: slideCount + " slides" + (severalSongs ? " in " + songCount + " songs" : "")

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
    // If the session selected the right-clicked slide, the keys now act on that slide (#560).
    function openFor(slide: var) {
        root.show(slide)
        if (root.selected)
            root.pick(root.slideKey)   // after show: opening its song in the session clears the pick
        menu.popup()
    }

    // Opens the menu for the selected slides (#567). `selection` has the properties above, `refusal` and
    // `itemBackground`. If they're all in one song, the session has selected them.
    function openForSeveral(selection: var) {
        root.show({ songId: "", slideKey: "", groupId: "", text: "", refusal: selection.refusal,
                    shownGroups: [], itemBackground: selection.itemBackground, source: null })
        root.several = true
        root.slides = selection.slides
        root.slideCount = selection.slideCount
        root.songCount = selection.songCount
        root.choices = SongLibrary.slideChoices(selection.slides)
        menu.popup()
    }

    // Makes a change from the menu. `inSession` makes it to the slides the session has selected.
    // `inSongs` makes it to `slides` in several songs, after asking, and returns why it couldn't, or "".
    // `question` starts the question, such as "Change the theme of".
    function change(question: string, inSession: var, inSongs: var) {
        if (!root.several)
            inSession()
        else if (root.severalSongs)
            severalDialog.ask(question, inSongs)
        else if (root.severalReady)
            inSession()
    }

    // Handles the Delete key on a slide (#557), with the menu's own checks and confirmation. `slide`
    // is the same as for openFor.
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

    function show(slide: var) {
        root.several = false
        root.songId = slide.songId
        root.slideKey = slide.slideKey
        root.groupId = slide.groupId
        root.slideText = slide.text
        root.refusal = slide.refusal
        root.shownGroups = slide.shownGroups
        root.itemBackground = slide.itemBackground
        root.source = slide.source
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
            visible: root.refusal !== ""
            height: visible ? implicitHeight : 0
            enabled: false
        }
        VMenuItem {
            objectName: "showSlideMenuCount"
            text: root.severalText
            visible: root.several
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
            // For several slides, it disables them all if any is enabled.
            readonly property bool enables: root.several ? !root.choices.enabled
                                                         : root.ready && !root.session.slideEnabled
            text: enables ? "Enable" : "Disable"
            enabled: root.several ? root.severalReady && !root.severalLive : root.ready && !root.live
            toolTip: root.severalLive ? root.severalLiveText : root.live ? root.removeTip : ""
            onTriggered: {
                const enable = enables
                root.change(text, () => root.session.setSlideEnabled(enable),
                            // One of them can go live while the question is open.
                            slides => root.severalLive ? root.severalLiveText : SongLibrary.setSlidesEnabled(slides, enable))
            }
        }
        VMenuSeparator {}
        // Sets the slide's own template (#531) for the song in every service. It takes precedence
        // over the item's template.
        // Like Transitions, it works on the slide that's on air. That slide stays on screen and
        // re-renders, as it does after a style change in Edit.
        TemplateChoiceMenu {
            objectName: "showSlideMenuThemes"
            title: "Themes"
            enabled: root.ready || root.severalReady
            chosen: root.several ? root.choices.templateId ?? "" : root.ready ? root.session.slideTemplateId : ""
            mixed: root.several && root.choices.templateMixed === true
            ownText: "The item's template"
            ownObjectName: "showSlideMenuThemeOwn"
            entryObjectNamePrefix: "showSlideMenuTheme_"
            templates: TemplateLibrary.entries.filter(t => t.kind === "lyrics")
            onChose: templateId => root.change("Change the theme of", () => root.session.setSlideTemplate(templateId),
                                               slides => SongLibrary.setSlidesTemplate(slides, templateId))
        }
        VMenuItem {
            objectName: "showSlideMenuTransitions"
            text: "Transitions…"
            enabled: root.ready || root.severalReady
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
            enabled: (root.ready || root.severalReady) && !root.itemBackground
            toolTip: root.itemBackground ? "This item has its own background, which shows over the slide's. Change it with Background… in the item's menu in the service list." : ""
            onTriggered: backgroundPicker.pick(root.several ? root.choices.backgroundId : root.session.slideBackgroundId,
                                               id => root.change("Change the background of",
                                                                 () => root.session.setSlideBackground(id),
                                                                 slides => SongLibrary.setSlidesBackground(slides, id)))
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
            enabled: (root.ready || (root.severalReady && !root.severalSongs)) && root.session.hasCopiedStyle
            onTriggered: {
                if (!root.session.pasteSlideStyle() && root.several)
                    refusedDialog.show("Couldn't paste the text style", root.session.warnings.join("\n"))
            }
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

        // For several songs, the edits wait here until Done, so a drag doesn't save them over and over.
        property var draft: ({})
        readonly property bool drafted: Object.keys(draft).length > 0
        onAboutToShow: draft = ({})

        contentItem: TransitionControls {
            objectName: "showSlideMenuTransitionControls"
            label: "Text"
            maxMs: root.session.maxTransitionMs
            transition: root.severalSongs ? Object.assign({}, root.choices.transition, transitionDialog.draft)
                                          : root.session.slideTransition
            overridden: root.severalSongs ? root.choices.transitionOverridden || transitionDialog.drafted
                                          : root.session.slideTransitionOverridden
            mixed: root.severalSongs ? root.choices.transitionMixed && !transitionDialog.drafted
                                     : root.several && root.session.slideTransitionMixed
            onEdited: change => {
                if (root.severalSongs)
                    transitionDialog.draft = Object.assign({}, transitionDialog.draft, change)
                else
                    root.session.setSlideTransition(change)
            }
            onResetRequested: {
                if (root.severalSongs)
                    transitionDialog.close()   // the question opens in its place
                root.change("Reset the transition of", () => root.session.resetSlideTransition(),
                            slides => SongLibrary.resetSlidesTransition(slides))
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
                    const draft = transitionDialog.draft
                    const drafted = transitionDialog.drafted
                    transitionDialog.close()
                    if (drafted)
                        severalDialog.ask("Change the transition of", slides => SongLibrary.setSlidesTransition(slides, draft))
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

    // Asks before a change to several songs (#567), which Undo can't take back. It changes `slides` as
    // they were when it asked.
    ConfirmDialog {
        id: severalDialog
        objectName: "showSlidesChangeDialog"
        iconName: "layers"
        acceptText: "Change"
        message: "It changes these songs in every service they're in, and can't be undone."

        property var change: null
        property var changedSlides: ({})

        function ask(question: string, change: var) {
            severalDialog.title = question + " " + root.severalText + "?"
            severalDialog.change = change
            severalDialog.changedSlides = root.slides
            severalDialog.open()
        }

        onAccepted: {
            const reason = severalDialog.change(severalDialog.changedSlides)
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
