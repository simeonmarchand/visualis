pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Show mode lists the whole open service (#156), the library song the operator picked, or a
// looked-up passage (#416).
Rectangle {
    id: view
    objectName: "showView"
    // The pane is one shade behind the sidebar and the right rail, which are bgPanel (#568).
    color: Theme.bgWindow

    // The view contract every mode's view keeps (#154).
    property bool available: true
    function commitPending() {
        slideMenu.commitPending()   // Quick Edit's typing (#530)
    }

    signal editRequested(string songId)
    signal labelSettingsRequested()   // as ShowSlideMenu's
    signal readingEditRequested(string itemId)   // #206
    signal slideBackgroundDropped(string songId, string slideKey, string assetId)   // #513
    // Selects slides `slideKeys` of song `songId` in `session` for the slide menu (#514) and returns
    // whether that worked. Main sets it, since the selection also changes what Edit shows.
    required property var selectSlides

    required property ItemActions itemActions   // the sidebar's

    // Edit's song session, which the slide menu edits through (#514).
    required property SongEditor session

    // What the toolbar names: the service, or the library song shown.
    readonly property string title: showsService ? ServiceList.openTitle
        : (slideGrid.title !== "" ? slideGrid.title : "Visualis")
    readonly property string subtitle: {
        if (showsService)
            return ServiceList.totals   // as the sidebar counts them: headers aren't items (#409)
        const parts = []
        if (slideGrid.title !== "")
            parts.push(slideGrid.passage ? "Looked up" : "Library")
        if (slideGrid.slideCountText !== "")
            parts.push(slideGrid.slideCountText)
        return parts.join("  \u00b7  ")
    }

    readonly property bool showsService: ServiceList.openId !== "" && ServiceList.showSource === ServiceList.Service

    // What's on screen when it isn't from this service: another service's item (still up after
    // that one was closed for this), a library song, or a looked-up passage. Until something in
    // this view goes live, Next steps through that item and not this service, so the operator
    // is told. It is "" otherwise.
    readonly property string liveElsewhereText: {
        switch (LiveState.origin) {
        case LiveState.Library:
            return "Live: " + LiveState.songTitle + ", from the library"
        case LiveState.Passage:
            return "Live: " + LiveState.songTitle + ", looked up"
        case LiveState.Service: {
            const id = LiveState.liveServiceId
            const service = id === ServiceList.openId ? undefined : ServiceList.services.find(s => s.id === id)
            return service ? "Live: " + service.title : ""
        }
        }
        return ""
    }

    // Scrolls the slides of a library song or a passage to the live slide. serviceGrid does this itself.
    function revealLive() {
        slideGrid.showRow(slideGrid.slides.findIndex(s => s.liveIndex === LiveState.slideIndex))
    }

    // Lists the live looked-up passage again, at its live slide, without taking it live again (#416).
    function listLivePassage() {
        PassageLookup.listLive()
        revealLive()
    }

    // The song slides that ⌘A, ⌘-click (#567) and Shift-click (#579) select. The slide menu changes all
    // of them at once. Selecting never changes what is live. Esc clears the output and keeps the
    // selection.
    ShowSelection {
        id: slideSelection
        onRangeRequested: (itemId, index) => {
            DeleteKey.pickKey("", view)   // as selectAllSlides does
            selectTo(view.showsService ? ServiceList.items.map(item => item.id) : [""], view.listedSlides(), itemId, index)
        }
    }
    readonly property bool canSelectSlides: showsService
        ? ServiceList.items.some(item => item.songId !== "" && item.hasSlides)
        : slideGrid.songId !== "" && slideGrid.slides.length > 0
    readonly property string selectionText: {
        const slides = slideSelection.count === 1 ? "1 slide selected" : slideSelection.count + " slides selected"
        const songs = slideSelection.songCount > 1 ? " in " + slideSelection.songCount + " songs" : ""
        // These are readings, text items, presentations and media. Their slides have no settings of their own.
        const others = slideSelection.skipped > 0 ? " \u00b7 " + slideSelection.skipped + " left out" : ""
        return slides + songs + others
    }

    // Selects the current item's slides, or the whole service's if the item's are already selected.
    function selectAllSlides() {
        DeleteKey.pickKey("", view)   // Delete, Cut, Copy, Paste and Duplicate act on one picked thing
        const items = view.listedSlides()
        const current = view.showsService ? serviceGrid.itemToSelect() : 0
        slideSelection.selectAll(items[current] ?? [], [].concat(...items))
    }
    // The slides Show lists, as one list per item. A library song counts as one item.
    function listedSlides(): var {
        return view.showsService ? serviceGrid.slidesByItem() : slideGrid.passage ? [] : [Array.from(slideGrid.slides)]
    }

    // The selection ends when Show lists something else, when the operator leaves Show, and when one slide
    // is picked.
    readonly property string listed: showsService ? "service:" + ServiceList.openId
        : slideGrid.passage ? "passage" : "song:" + SongLibrary.selectedId
    onListedChanged: slideSelection.reset()
    onVisibleChanged: {
        if (!visible)
            slideSelection.reset()
    }
    Connections {
        target: DeleteKey
        function onPickedChanged() {
            if (SlidePicks.read(DeleteKey.picked).songId !== "")
                slideSelection.clear()
        }
    }
    Connections {
        target: view.session
        // Show listed the stored song until now, so a key can name a different slide (#560).
        function onHeldEditSaved() { slideSelection.reset() }
    }

    VCallout {
        id: liveElsewhere
        objectName: "liveElsewhere"
        // Over the service, or over a library song while no passage is listed, where the
        // button below is the way back to the passage on screen (#416).
        visible: text !== "" && (view.showsService || (LiveState.origin === LiveState.Passage && !slideGrid.passage))
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.md
        compact: true
        tone: LiveMark.onScreen ? "live" : "neutral"
        icon: "monitor"
        text: view.liveElsewhereText
        font: Theme.fontBodyMedium
        singleLine: true

        VButton {
            objectName: "listLivePassage"
            visible: LiveState.origin === LiveState.Passage
            text: "Show slides"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            onClicked: view.listLivePassage()
        }
    }

    ServiceGridView {
        id: serviceGrid
        matte: view.color
        selection: slideSelection
        itemActions: view.itemActions
        spaceMenu: gridSpaceMenu
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: serviceBar.top
        anchors.top: liveElsewhere.visible ? liveElsewhere.bottom : parent.top
        anchors.topMargin: Theme.md
        visible: view.showsService
        onEditRequested: songId => view.editRequested(songId)
        onReadingEditRequested: itemId => view.readingEditRequested(itemId)
        onSlideBackgroundDropped: (songId, slideKey, assetId) => view.slideBackgroundDropped(songId, slideKey, assetId)
        // The menu edits the slide the session selects, so the slide is selected first.
        slideMenuFor: (itemIndex, slide, source) => view.selectionMenu(slide, itemIndex)
            ?? (slide.slideKey ? slideMenu.menuFor(menuSlide(itemIndex, slide, source)) : itemMenuFor(itemIndex, slide))
        selectionMenuOpen: slideMenu.openForSelection
        onSlideDeleteRequested: (itemIndex, slide, source) => slideMenu.askDelete(menuSlide(itemIndex, slide, source))

        // A slide that isn't a song slide has its item's menu (#570).
        function itemMenuFor(itemIndex: int, slide: var): VMenu {
            const slides = view.itemSlides(itemIndex, [slide.itemSlideKey], slide.liveIndex + 1)
            if (!slides)
                return null
            slideItemMenu.slides = slides
            slideItemMenu.forItemId = slides.item.id
            return slideItemMenu
        }

        function menuSlide(itemIndex: int, slide: var, source: Item): var {
            const item = ServiceList.items[itemIndex]
            return {
                slides: view.slidesOf(slide),
                groupId: slide.groupId,
                text: slide.text,
                refusal: view.selectForMenu(view.slidesOf(slide)),
                shownGroups: ServiceList.slidesFor(itemIndex).map(s => s.groupId),
                itemBackground: item !== undefined && item.backgroundId !== "",
                itemSlides: view.itemSlides(itemIndex, [slide.itemSlideKey], slide.liveIndex + 1),
                picks: slideSelection.count === 0,
                source: source
            }
        }
    }

    ItemMenu {
        id: slideItemMenu
        objectName: "slideItemMenu"
        actions: view.itemActions
        onEditRequested: songId => view.editRequested(songId)
        onReadingEditRequested: itemId => view.readingEditRequested(itemId)
    }

    // The menu of the grid's empty space adds an item. It also has the commands of the buttons under the grid (#570).
    AddItemMenu {
        id: gridSpaceMenu
        objectName: "gridSpaceMenu"
        actions: view.itemActions
        forSpace: true

        VMenuSeparator {}
        ThumbnailSizeItem { objectName: "spaceSmaller"; control: sizeControl; offered: serviceGrid.gridView }
        ThumbnailSizeItem { objectName: "spaceLarger"; control: sizeControl; grows: true; offered: serviceGrid.gridView }
        VMenu {
            objectName: "spaceViewMenu"
            title: "View"
            minimumWidth: 120

            component ViewItem: VMenuItem {
                required property int choice
                inChoiceList: true
                chosen: ServiceGridSettings.view === choice
                onTriggered: serviceGrid.showView(choice)
            }
            ViewItem { objectName: "spaceViewGrid"; text: "Grid"; choice: ServiceGridSettings.Grid }
            ViewItem { objectName: "spaceViewList"; text: "List"; choice: ServiceGridSettings.List }
            ViewItem { objectName: "spaceViewText"; text: "Text"; choice: ServiceGridSettings.Text }
        }
    }

    // Runs the Edit menu's command on a song slide that Show lists (#558). If the slide was scrolled out
    // of view after it was picked, this scrolls it back first.
    function runOnSlide(command: string, songId: string, slideKey: string) {
        const found = view.findSlide(songId, slideKey)
        if (found.slide === undefined)
            return
        const scroll = !DeleteKey.isOnScreen()
        if (view.showsService) {
            if (scroll)
                serviceGrid.showRow(found.row, ListView.Contain)
            slideMenu.run(command, serviceGrid.menuSlide(found.itemIndex, found.slide, null))
        } else {
            if (scroll)
                slideGrid.showRow(found.row)
            slideMenu.run(command, slideGrid.menuSlide(found.slide, null))
        }
    }

    // One listed slide, in the format ShowSelection.keysBySong() uses for several. A slide that isn't a
    // song slide has no key, so the result is {}.
    function slidesOf(slide: var): var {
        return (slide.slideKey ?? "") !== "" ? { [slide.songId]: [slide.slideKey] } : ({})
    }

    // Selects `slides` in the session, for the slide menu or a key. It does this only if they're all in one
    // song, because the session holds one song. Returns why the session refused, or "".
    function selectForMenu(slides: var): string {
        const songIds = Object.keys(slides)
        return songIds.length !== 1 || view.selectSlides(songIds[0], slides[songIds[0]]) ? "" : view.session.slideRefusal()
    }

    // Returns the slides of service item `itemIndex` that Time on Screen (#602) and Run Macro (#604) change, or
    // null if there's no such item. `keys` is empty if any of the slides isn't in the item. `ownSeconds` is the
    // slides' own time, 0 if they have none, or -1 if their times differ. `macro` is the first slide's macro, as
    // {id, name}, or {} for none. `macroMixed` is true if another slide has a different macro. `slideNumber` is
    // the number of the clicked slide, or 0 for a disabled slide. The key can't replace the number, because a
    // repeated section's slides have the same key.
    function itemSlides(itemIndex: int, keys: var, slideNumber: int): var {
        const item = ServiceList.items[itemIndex]
        if (item === undefined)
            return null
        const slides = ServiceList.slidesFor(itemIndex).filter(s => keys.includes(s.itemSlideKey))
        const own = slides.map(s => s.ownSeconds)
        return {
            serviceId: ServiceList.openId,
            item: item,
            keys: keys.every(key => slides.some(s => s.itemSlideKey === key)) ? keys : [],
            ownSeconds: own.every(seconds => seconds === own[0]) ? own[0] ?? 0 : -1,
            macro: slides[0]?.macro ?? ({}),
            macroMixed: slides.some(s => s.macro.id !== slides[0].macro.id),
            slideNumber: slideNumber
        }
    }

    // If the right-clicked `slide` is one of several selected, returns the slide menu, set up for the selection
    // (#567). Otherwise it returns null, and the menu is for `slide` alone. The selection stays, as in Finder (#570).
    // `itemIndex` is the service item the slide was clicked in, or -1 for a library song.
    function selectionMenu(slide: var, itemIndex: int): VMenu {
        if (slideSelection.count < 2 || !slideSelection.contains(slide.songId ?? "", slide.slideKey ?? ""))
            return null
        const slides = slideSelection.keysBySong()
        // An item's own background shows instead of the slides' backgrounds.
        const covered = view.showsService && ServiceList.items.every((item, index) => item.backgroundId !== ""
            || !ServiceList.slidesFor(index).some(s => slideSelection.contains(s.songId, s.slideKey)))
        // Read `refusal` after everything that reads the selection. It can save an edit the session holds, and
        // the save ends the selection. Read `itemSlides` after `refusal`, to get the slides as they are after
        // that edit.
        return slideMenu.menuFor({ slides: slides, itemBackground: covered, refusal: view.selectForMenu(slides),
                                   itemSlides: view.itemSlides(itemIndex, [].concat(...Object.values(slides)), slide.liveIndex + 1) })
    }

    // Where Show lists a song slide. The result's `slide` is undefined if Show doesn't list it.
    function findSlide(songId: string, slideKey: string): var {
        return view.showsService ? serviceGrid.findSlide(songId, slideKey) : slideGrid.findSlide(songId, slideKey)
    }

    // The menu bar and imports can change what Show lists without a click in Show. This clears the pick
    // if Show no longer lists the slide.
    function dropStalePick() {
        const pick = SlidePicks.read(DeleteKey.picked)
        if (pick.songId !== "" && view.findSlide(pick.songId, pick.slideKey).slide === undefined)
            DeleteKey.forget("showSlide")
        if (slideSelection.count > 0)
            slideSelection.keepOnly([].concat(...view.listedSlides()))
    }
    Connections {
        target: ServiceList
        function onServiceChanged() { Qt.callLater(view.dropStalePick) }
        function onSelectionChanged() { Qt.callLater(view.dropStalePick) }
    }
    Connections {
        target: SongLibrary
        function onSelectionChanged() { Qt.callLater(view.dropStalePick) }
    }

    ShowSlideMenu {
        id: slideMenu
        session: view.session
        actions: view.itemActions
        onSlidesRenumbered: (songId, groupId) => {
            if (slideSelection.keysOf(songId).some(key => key.startsWith(groupId + "/")))
                slideSelection.clear()
        }
        onEditRequested: songId => view.editRequested(songId)
        onLabelSettingsRequested: view.labelSettingsRequested()
    }

    // Opens the operator's transition for `layer`, as the layer's button in the bottom bar does (#572).
    function editTransition(layer: string) {
        (layer === "content" ? textTransition : backgroundTransition).edit()
    }

    // The operator's transition for one layer (#414). A button shows its name and opens the kind
    // and length controls above it. The button is highlighted while the transition is set, since
    // it overrides every slide's.
    component OperatorTransitionButton: VButton {
        id: button
        required property string liveLayer   // as LiveState.setOperatorTransition names it
        required property string label
        // {kind, ms, text}. Kind is "" while the layer follows its templates.
        readonly property var chosen: LiveState.operatorTransitions[liveLayer]
        objectName: liveLayer + "OperatorTransition"
        compact: true
        focusPolicy: Qt.NoFocus   // the arrow keys keep stepping through slides after a click
        variant: chosen.kind !== "" ? "primary" : "secondary"
        text: label + ": " + (chosen.kind !== "" ? chosen.text : "Template")
        onClicked: popup.opened ? popup.close() : popup.open()
        function edit() { popup.open() }

        VTooltip {
            visible: button.hovered && !popup.opened
            text: "The " + button.label.toLowerCase() + " transition for what goes live next, over every slide's own"
        }

        Popup {
            id: popup
            objectName: button.liveLayer + "OperatorTransitionPopup"
            y: -height - 4
            padding: Theme.sm + 2
            // Takes keyboard focus while open, as a menu does, so Esc closes it and never clears the screen.
            focus: true
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
            CountsAsOpen { open: popup.visible }
            background: Rectangle {
                radius: Theme.radiusMd
                color: Theme.bgElevated
                border.width: 1
                border.color: Theme.borderDefault
            }
            contentItem: TransitionControls {
                objectName: button.liveLayer + "TransitionControls"
                label: button.label
                labelWidth: -1   // as wide as its text
                followText: "Template"
                maxMs: LiveState.maxTransitionMs
                transition: button.chosen
                onEdited: change => LiveState.setOperatorTransition(button.liveLayer, change)
            }
        }
    }

    // The operator's transitions, the view buttons and the grid's tile size control go under the
    // service, as in ProPresenter (#410). The transitions also show under a library song or a
    // passage. On a narrow pane they take a line of their own.
    Rectangle {
        id: serviceBar
        objectName: "serviceBar"
        // Opaque: header icons have been seen drawing past the grid's clip in offscreen grabs.
        color: view.color
        readonly property int lineHeight: 36
        readonly property bool stacked: viewControls.visible
            && transitionButtons.implicitWidth + viewControls.implicitWidth + 3 * Theme.md > width
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        // The selection has its own line, so it fits in a pane of any width (#567).
        readonly property int selectionHeight: slideSelection.count > 0 ? lineHeight : 0
        height: selectionHeight + (stacked ? 2 * lineHeight : lineHeight)

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 1
            color: Theme.borderSubtle
        }

        Rectangle {
            id: selectionBar
            objectName: "selectionBar"
            visible: slideSelection.count > 0
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: serviceBar.lineHeight
            color: Theme.accentMuted

            // A click on × or on a slide closes the bar, and the slides under the pointer can move. The second
            // click of a double-click must not take another slide live.
            SecondClickFilter {
                item: selectionBar
                open: slideSelection.count > 0
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.md
                spacing: Theme.sm

                Text {
                    objectName: "selectionText"
                    Layout.fillWidth: true
                    text: view.selectionText
                    font: Theme.fontBodyMedium
                    color: Theme.textPrimary
                    elide: Text.ElideRight
                }
                VIconButton {
                    objectName: "clearSelection"
                    iconName: "x"
                    compact: true
                    tooltipText: "Clear selection"
                    focusPolicy: Qt.NoFocus   // the arrow keys keep stepping through slides after a click
                    onClicked: slideSelection.reset()
                }
            }
        }

        RowLayout {
            id: transitionButtons
            objectName: "operatorTransitions"
            anchors.left: parent.left
            anchors.leftMargin: Theme.md
            y: serviceBar.selectionHeight + Math.round((serviceBar.lineHeight - height) / 2)
            spacing: Theme.sm

            OperatorTransitionButton { id: textTransition; liveLayer: "content"; label: "Text" }
            OperatorTransitionButton { id: backgroundTransition; liveLayer: "background"; label: "Background" }
        }

        RowLayout {
            id: viewControls
            visible: view.showsService
            anchors.right: parent.right
            anchors.rightMargin: Theme.md
            y: serviceBar.selectionHeight + Math.round((serviceBar.lineHeight - height) / 2) + (serviceBar.stacked ? serviceBar.lineHeight : 0)
            spacing: Theme.sm

            ThumbnailSizeControl {
                id: sizeControl
                namePrefix: "service"
                visible: serviceGrid.gridView
                from: ServiceGridSettings.minTileWidth
                to: ServiceGridSettings.maxTileWidth
                value: ServiceGridSettings.tileWidth
                onMoved: size => serviceGrid.setTileWidth(size)
            }

            VSegmentedControl {
                id: viewPicker
                objectName: "serviceViewPicker"
                compact: true
                containerColor: Theme.bgRecessed   // its usual color is this bar's
                // Not focusable, so the arrow keys keep stepping through slides after a click here.
                segmentFocusPolicy: Qt.NoFocus
                model: [
                    { icon: "show", tooltip: "Grid", value: ServiceGridSettings.Grid, objectName: "serviceViewGrid" },
                    { icon: "list", tooltip: "List", value: ServiceGridSettings.List, objectName: "serviceViewList" },
                    { icon: "type", tooltip: "Text", value: ServiceGridSettings.Text, objectName: "serviceViewText" }
                ]
                currentIndex: model.findIndex(entry => entry.value === ServiceGridSettings.view)
                onActivated: index => serviceGrid.showView(model[index].value)
            }
        }
    }

    // A library song or a looked-up passage. When the whole service is shown, it lists the
    // service's items instead.
    SlideGrid {
        id: slideGrid
        color: view.color
        selection: slideSelection
        itemActions: view.itemActions
        readonly property bool passage: ServiceList.showSource === ServiceList.Passage
        visible: !view.showsService
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: serviceBar.top
        anchors.top: liveElsewhere.visible ? liveElsewhere.bottom : parent.top
        anchors.margins: Theme.md
        title: passage ? PassageLookup.title : SongLibrary.selectedTitle
        // This is empty while the service is listed, so an edit to the selected song doesn't rebuild hidden tiles.
        slides: view.showsService ? [] : passage ? PassageLookup.slides : SongLibrary.selectedSlides
        songId: passage ? "" : SongLibrary.selectedId
        addable: passage
        // A song live from a service item may use another arrangement than the library's,
        // and a library song edited via saveSong stays on its old live snapshot until the next
        // go-live (#44, #534).
        showingLive: passage ? LiveState.itemId === PassageLookup.itemId
            : LiveState.songId !== "" && LiveState.itemId === ""
              && LiveState.songId === SongLibrary.selectedId && SongLibrary.selectedMatchesLive()
        onTileClicked: index => {
            if (showingLive)
                Commands.run("goto_slide", index)
            else if (passage)
                PassageLookup.goLive(index)   // in no service: no command names it
            else
                SongLibrary.goLive(index)   // a library song isn't a service item: no command names it
        }
        slideMenuFor: (slide, source) => slideGrid.passage ? slideGrid.spaceMenu
            : view.selectionMenu(slide, -1) ?? slideMenu.menuFor(menuSlide(slide, source))
        selectionMenuOpen: slideMenu.openForSelection
        onSlideDeleteRequested: (slide, source) => slideMenu.askDelete(menuSlide(slide, source))

        function menuSlide(slide: var, source: Item): var {
            return {
                slides: view.slidesOf(slide),
                groupId: slide.groupId ?? "",
                text: slide.text ?? "",
                refusal: view.selectForMenu(view.slidesOf(slide)),
                shownGroups: slideGrid.slides.map(s => s.groupId ?? ""),
                itemBackground: false,
                picks: slideSelection.count === 0,
                source: source
            }
        }
        onEditRequested: songId => view.editRequested(songId)
        onAddRequested: PassageLookup.addToService()
    }
}
