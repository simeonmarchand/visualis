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
    signal readingEditRequested(string itemId)   // #206
    signal slideBackgroundDropped(string songId, string slideKey, string assetId)   // #513
    // Selects slide `slideKey` of song `songId` in `session` for the slide menu (#514) and returns
    // whether that worked. Main sets it, since the selection also changes what Edit shows.
    required property var selectSlide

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
        if (LiveState.itemId === "")
            return LiveState.songId !== "" ? "Live: " + LiveState.songTitle + ", from the library" : ""
        const id = LiveState.liveServiceId
        if (LiveState.fromNoService)
            return "Live: " + LiveState.songTitle + ", looked up"
        if (id === "" || id === ServiceList.openId)
            return ""
        const service = ServiceList.services.find(s => s.id === id)
        return service ? "Live: " + service.title : ""
    }

    VCallout {
        id: liveElsewhere
        objectName: "liveElsewhere"
        // Over the service, or over a library song while no passage is listed, where the
        // button below is the way back to the passage on screen (#416).
        visible: text !== "" && (view.showsService || (LiveState.fromNoService && !slideGrid.passage))
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.md
        compact: true
        tone: "live"
        icon: "monitor"
        text: view.liveElsewhereText
        font: Theme.fontBodyMedium
        singleLine: true

        // Its slides back in view where the reader is, without taking it live again (#416).
        VButton {
            objectName: "listLivePassage"
            visible: LiveState.fromNoService
            text: "Show slides"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            onClicked: PassageLookup.listLive()
        }
    }

    ServiceGridView {
        id: serviceGrid
        matte: view.color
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
        onSlideMenuRequested: (itemIndex, slide, source) => slideMenu.openFor(menuSlide(itemIndex, slide, source))
        onSlideDeleteRequested: (itemIndex, slide, source) => slideMenu.askDelete(menuSlide(itemIndex, slide, source))

        function menuSlide(itemIndex: int, slide: var, source: Item): var {
            const item = ServiceList.items[itemIndex]
            return {
                songId: slide.songId,
                slideKey: slide.slideKey,
                groupId: slide.groupId,
                text: slide.text,
                refusal: view.selectForMenu(slide.songId, slide.slideKey),
                shownGroups: ServiceList.slidesFor(itemIndex).map(s => s.groupId),
                itemBackground: item !== undefined && item.backgroundId !== "",
                source: source
            }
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

    // Selects a slide in the session for the slide menu or a key. Returns why the session refused, or
    // "". A slide that isn't a song slide has no key, so there is nothing to select and it returns "".
    function selectForMenu(songId: string, slideKey: string): string {
        return slideKey === "" || view.selectSlide(songId, slideKey) ? "" : view.session.slideRefusal()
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
        onEditRequested: songId => view.editRequested(songId)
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
        height: stacked ? 2 * lineHeight : lineHeight

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 1
            color: Theme.borderSubtle
        }

        RowLayout {
            id: transitionButtons
            objectName: "operatorTransitions"
            anchors.left: parent.left
            anchors.leftMargin: Theme.md
            y: Math.round((serviceBar.lineHeight - height) / 2)
            spacing: Theme.sm

            OperatorTransitionButton { liveLayer: "content"; label: "Text" }
            OperatorTransitionButton { liveLayer: "background"; label: "Background" }
        }

        RowLayout {
            id: viewControls
            visible: view.showsService
            anchors.right: parent.right
            anchors.rightMargin: Theme.md
            y: Math.round((serviceBar.lineHeight - height) / 2) + (serviceBar.stacked ? serviceBar.lineHeight : 0)
            spacing: Theme.sm

            ThumbnailSizeControl {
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
        readonly property bool passage: ServiceList.showSource === ServiceList.Passage
        visible: !view.showsService
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: serviceBar.top
        anchors.top: liveElsewhere.visible ? liveElsewhere.bottom : parent.top
        anchors.margins: Theme.md
        title: passage ? PassageLookup.title : SongLibrary.selectedTitle
        slides: passage ? PassageLookup.slides : SongLibrary.selectedSlides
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
        onSlideMenuRequested: (slide, source) => {
            if (!slideGrid.passage)
                slideMenu.openFor(menuSlide(slide, source))
        }
        onSlideDeleteRequested: (slide, source) => slideMenu.askDelete(menuSlide(slide, source))

        function menuSlide(slide: var, source: Item): var {
            const key = slide.slideKey ?? ""
            const id = slide.songId ?? ""
            return {
                songId: id,
                slideKey: key,
                groupId: slide.groupId ?? "",
                text: slide.text ?? "",
                refusal: view.selectForMenu(id, key),
                shownGroups: slideGrid.slides.map(s => s.groupId ?? ""),
                itemBackground: false,
                source: source
            }
        }
        onEditRequested: songId => view.editRequested(songId)
        onAddRequested: PassageLookup.addToService()
    }
}
