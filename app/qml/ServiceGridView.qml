pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Qt.labs.qmlmodels
import Visualis.Ui

// Show mode's whole service (#156). Each item's header comes first, then the item's slides in rows
// of tiles. The list and text views show one slide per row instead (#410). The ListView recycles
// rows through reuseItems, so a long service creates only a screenful of tiles. Clicking a tile or
// row takes its slide live. A disabled slide's tile is dimmed, and the slide can't go live (#533).
// The slide numbers and the live and NEXT marks count only enabled slides, as LiveState does.
ListView {
    id: list
    objectName: "serviceGrid"
    clip: true
    reuseItems: true
    // A tile click focuses the list; the arrows are the live keys, not the list's own.
    keyNavigationEnabled: false
    boundsBehavior: Flickable.StopAtBounds
    boundsMovement: Flickable.StopAtBounds
    leftMargin: Theme.md
    rightMargin: Theme.md
    bottomMargin: Theme.md
    ScrollBar.vertical: VScrollBar {}

    signal editRequested(string songId)
    signal readingEditRequested(string itemId)   // #206
    // Media dropped on slide `slideKey` of song `songId` (#513).
    signal slideBackgroundDropped(string songId, string slideKey, string assetId)
    // A function that returns the menu for slide `slide` of item `itemIndex` (#514), as MenuTarget.menu does.
    // `slide` is a map from ServiceList::slidesFor; its ids are "" for a slide that isn't a song slide. `source`
    // is the tile or row that Quick Edit opens over (#530).
    required property var slideMenuFor
    // The open slide menu is about all the selected slides.
    property bool selectionMenuOpen: false
    signal slideDeleteRequested(int itemIndex, var slide, Item source)   // the Delete key (#557)

    // Which service item currently has its inline Arrangements drawer expanded (#189).
    property string openArrangementsItemId: ""

    Connections {
        target: ServiceList
        function onServiceChanged() {
            if (list.openArrangementsItemId !== ""
                && list.indexOfItem(list.openArrangementsItemId) < 0)
                list.openArrangementsItemId = ""
        }
    }

    // The live slide, when its item is in the open service; -1 otherwise. Items are found by
    // id: LiveState's list and the one shown may differ in order (#176).
    readonly property bool isLiveService: ServiceList.openId !== "" && LiveState.serviceId === ServiceList.openId
    readonly property int liveItem: isLiveService ? indexOfItem(LiveState.itemId) : -1
    readonly property int liveSlide: liveItem >= 0 ? LiveState.slideIndex : -1
    // Where Next goes: the NEXT mark.
    readonly property int nextItem: isLiveService ? indexOfItem(LiveState.nextItemId) : -1
    readonly property int nextSlide: isLiveService ? LiveState.nextSlideIndex : -1
    // The id of the item last picked in the sidebar, or "" for none. Its first slide that can go live
    // stays marked until another item is selected, something goes live, or another service opens
    // (#512). An item whose slides are all disabled gets no mark (#533).
    property string pickedItemId: ""
    readonly property int pickedItem: indexOfItem(pickedItemId)
    // Compared by identity to decide when the mark ends, because a reorder moves liveItem without
    // anything new going live.
    readonly property string liveAndOpen: [ServiceList.openId, LiveState.serviceId, LiveState.itemId,
                                           LiveState.slideIndex].join(" ")
    onLiveAndOpenChanged: {
        if (LiveState.inAutoStep())
            return
        pickedItemId = ""
        noteFollowed()
    }

    readonly property bool gridView: ServiceGridSettings.view === ServiceGridSettings.Grid
    // The list view shows one slide per row, with the slide's tile as a thumbnail. The text view
    // has no thumbnail.
    readonly property bool thumbnails: ServiceGridSettings.view === ServiceGridSettings.List
    required property ShowSelection selection   // Show mode's selection of several slides (#567)
    required property color matte   // the color behind the list, for the tiles' corners
    readonly property int gutter: Theme.md
    // The space between two slide rows. Each row has half of it above and half below.
    readonly property int rowGap: gridView ? gutter : Theme.sm
    // The extra space under an item's last slide row (#568). It isn't above the next header, so a
    // header scrolled to the top still has its bar there. Collapsed items don't get this space.
    readonly property int itemGap: Theme.lg
    readonly property int minTileWidth: ServiceGridSettings.tileWidth
    readonly property int columns: !gridView ? 1
        : Math.max(1, Math.floor((width - leftMargin - rightMargin + gutter) / (minTileWidth + gutter)))
    readonly property int tileWidth: Math.max(1, Math.floor((width - leftMargin - rightMargin + gutter) / columns) - gutter)

    function indexOfItem(id: string): int {
        return id === "" ? -1 : ServiceList.items.findIndex(i => i.id === id)
    }

    // Scrolls so item `itemIndex`'s slide `slide` is in view (its header when collapsed).
    function reveal(itemIndex: int, slide: int) {
        showRow(gridModel.rowOf(itemIndex, slide), ListView.Contain)
    }

    // Brings the live slide into view, which doesn't count as the operator scrolling.
    function revealLive(itemIndex: int, slide: int) {
        const before = scrolled
        reveal(itemIndex, slide)
        scrolled = before
    }

    // Scrolls model row `row` to `mode`, a ListView.PositionMode.
    function showRow(row: int, mode: int) {
        if (row < 0)
            return
        // Rows differ in height, so the list estimates its length from the rows made so far, and
        // a far row can land outside the view until the rows on the way exist. Once laid
        // out, a second pass puts it right.
        const before = contentY
        positionViewAtIndex(row, mode)
        forceLayout()
        positionViewAtIndex(row, mode)
        if (contentY !== before)
            scrolled = true
    }

    // A selected item comes into view: its header, or the live slide when it's the live item.
    // That covers an item added, relinked or left blank, and the live item when its service opens
    // (ServiceList::select). A selection always counts, even of the item already selected, and
    // ends an earlier pick's mark.
    // A pick in the sidebar (ServiceList::pick, after select) then scrolls the item to the top and
    // marks its first slide, or puts its header at the top when it shows no slides (#512). The live
    // item keeps its live slide in view. Nothing goes live.
    Connections {
        target: ServiceList
        function onItemPicked(index: int) {
            list.pickedItemId = ""
            if (index >= 0 && index === list.liveItem)
                list.revealLive(list.liveItem, list.liveSlide)
            else if (index >= 0)
                list.reveal(index, -1)
        }
        function onOperatorPicked(index: int) {
            if (index < 0 || index === list.liveItem)
                return
            list.pickedItemId = ServiceList.items[index].id
            list.showRow(gridModel.firstRowOf(index), ListView.Beginning)
            list.scrolled = true   // also when that row was already at the top
        }
    }

    // Every live change that someone made brings the live slide into view, however the operator
    // scrolled or picked before (#184).
    // An automatic step (#377) must not move the slides under the mouse. The list follows one only if
    // the slide before it was in view and the operator hasn't scrolled since they last took a slide live.
    // It doesn't follow while the operator drags a file over a tile, uses an Arrangements bar, or has a
    // menu or dialog open.
    onLiveItemChanged: followLive()
    onLiveSlideChanged: followLive()
    property string followedItemId: ""   // the live slide as of the last followLive()
    property int followedSlide: -1
    property Item dropTile: null         // the tile that a file is dragged over
    property Item busyHeader: null       // the header whose Arrangements bar has a name or a drag in progress
    // The operator scrolled away from where the live slide last brought the list: with the wheel, the
    // trackpad or the scroll bar, or by picking an item or a command that shows another row. An item
    // they add or link counts too when the list scrolls to it: the list stays there until they take a
    // slide live.
    property bool scrolled: false
    onContentYChanged: {
        if (moving || ScrollBar.vertical.pressed)
            scrolled = true
    }
    Connections {
        target: LiveState
        function onSlideWentLive() {
            if (!LiveState.inAutoStep())
                list.scrolled = false
        }
    }
    readonly property string openServiceId: ServiceList.openId
    onOpenServiceIdChanged: scrolled = false
    function followLive() {
        const automatic = LiveState.inAutoStep()
        const follows = !scrolled && !moving && dropTile === null && busyHeader === null
            && OpenDialogs.count === 0 && inView(followedItemId, followedSlide)
        noteFollowed()
        if (!automatic)
            scrollToLive()
        else if (follows)   // liveItem changes before liveSlide, so this reads both from LiveState
            revealLive(indexOfItem(LiveState.itemId), LiveState.slideIndex)
    }
    function noteFollowed() {
        followedItemId = LiveState.itemId
        followedSlide = LiveState.slideIndex
    }
    // Whether the row that shows this slide is wholly in view, or fills the view.
    function inView(itemId: string, slide: int): bool {
        const row = itemAtIndex(gridModel.rowOf(indexOfItem(itemId), slide))
        if (row === null)
            return false
        const above = row.y - contentY, below = contentY + height - (row.y + row.height)
        return (above > -1 && below > -1) || (above < 1 && below < 1)
    }
    // The operator's view and tile size go through these, not straight to ServiceGridSettings.
    // Picking another view, or a size that changes the columns, remakes the rows in new places.
    // Once they're remade, the live slide is found again or, with nothing live, the item that was
    // at the top goes back there. A click on the view already shown, or a size that leaves the
    // columns as they were, moves nothing, so the operator's scroll stays put. A resize or the
    // window opening never scrolls.
    function showView(view: int) {
        if (view === ServiceGridSettings.view)
            return
        const top = topItem()
        ServiceGridSettings.view = view
        restorePlace(top)
    }
    function setTileWidth(width: int) {
        const before = columns
        const top = topItem()
        ServiceGridSettings.tileWidth = width
        if (columns !== before)
            restorePlace(top)
    }
    // The item whose row is at the top of the view, or -1 when there are no rows. A layout pass
    // can leave contentY less than a pixel above a row's top (#503), so a row that shows less than
    // a pixel doesn't count. A slide row that shows only the space under its slides doesn't either (#568).
    function topItem(): int {
        const row = indexAt(0, contentY + 1)
        const item = gridModel.itemIndexAt(row)
        if (row === gridModel.rowOf(item, -1))
            return item   // a header, or no row
        return gridModel.itemIndexAt(indexAt(0, contentY + rowGap / 2 + itemGap))
    }
    // The top item to put back, until the rows are remade; -2 when nothing is waiting. Changes
    // that come before then keep the first one's: the rows in view are still the old ones.
    property int placeToRestore: -2
    function restorePlace(top: int) {
        if (placeToRestore !== -2)
            return
        placeToRestore = top
        Qt.callLater(() => {
            const place = placeToRestore
            placeToRestore = -2
            if (liveItem >= 0)
                scrollToLive()
            else if (place >= 0)
                showRow(gridModel.rowOf(place, -1), ListView.Beginning)
        })
    }
    function scrollToLive() {
        if (liveItem < 0)
            return
        revealLive(liveItem, liveSlide)
    }

    // ListView guesses where its ends are from the rows it has made so far. Headers are far
    // shorter than slide rows, so the guess is hundreds of px off until the end row is made,
    // and a trackpad swipe kept the ends it saw when it began: it ran past the real top or
    // bottom, then sprang back (#184). boundsMovement holds scrolls to the ends as they are
    // now; when the guess moves an end past where the content already is, snap to it.
    property bool snapping: false
    onOriginYChanged: snapToEnds()
    onContentHeightChanged: snapToEnds()
    function snapToEnds() {
        if (snapping)
            return
        const top = originY - topMargin
        const bottom = Math.max(top, originY + contentHeight + bottomMargin - height)
        const y = Math.min(Math.max(contentY, top), bottom)
        if (y === contentY)
            return
        snapping = true
        contentY = y
        snapping = false
    }

    // `liveIndex` is -1 for a disabled slide, because a disabled slide can't go live (#533).
    // After a click takes a slide live, the Delete key must not act on that slide (#557). So a left
    // click picks a slide only if the slide is disabled. `index` also counts the disabled slides.
    function tileClicked(itemIndex: int, index: int, slide: var, target: DeleteTarget, modifiers: int) {
        list.forceActiveFocus()   // out of any text field, so keys drive slides again
        if (list.selection.clicked(slide.songId, slide.slideKey, ServiceList.items[itemIndex].id, index, modifiers))
            return
        const liveIndex = slide.liveIndex
        if (liveIndex < 0) {
            DeleteKey.pick(target)
            return
        }
        if (itemIndex === liveItem)
            Commands.run("goto_slide", liveIndex)
        else
            ServiceList.goLive(itemIndex, liveIndex)
    }

    // The slides of every item, including collapsed items, for ⌘A (#567) and Shift-click (#579).
    function slidesByItem(): var {
        return ServiceList.items.map((item, index) => ServiceList.slidesFor(index))
    }

    // The item whose slides ⌘A selects first. It's the one picked in the sidebar, else the live one, else
    // the one at the top of the view. It's -1 if there is none.
    function itemToSelect(): int {
        return pickedItem >= 0 ? pickedItem : liveItem >= 0 ? liveItem : topItem()
    }

    // The key of a slide's DeleteTarget, or "" for a slide that isn't a song slide.
    function deleteKeyOf(slide: var): string {
        return SlidePicks.inShow(slide?.songId ?? "", slide?.slideKey ?? "")
    }

    // The key of a slide's MenuTarget. A song slide's own key can't name it, because a repeated section has
    // the same slides.
    function menuKeyOf(itemIndex: int, slide: int): string {
        return "slide:" + (ServiceList.items[itemIndex]?.id ?? "") + ":" + slide
    }

    // Where the grid lists a song slide, from ServiceGridModel::findSlide.
    function findSlide(songId: string, slideKey: string): var {
        return gridModel.findSlide(songId, slideKey)
    }

    // Returns whether item `itemIndex`'s slide `liveIndex` is slide `markedSlide` of item
    // `markedItem`, the slide the live or NEXT mark points to. It's false for a disabled slide, even
    // when the mark's slide is -1 too.
    function marks(itemIndex: int, liveIndex: int, markedItem: int, markedSlide: int): bool {
        return liveIndex >= 0 && itemIndex === markedItem && liveIndex === markedSlide
    }

    // The header settings menu (#412) holds the colors from Theme.headerColors, Rename and Remove.
    // Its items act on the service and header the menu opened for. The menu closes if that service
    // closes or the header is removed.
    VMenu {
        id: headerMenu
        objectName: "headerMenu"
        minimumWidth: 200
        property string serviceId: ""
        property string itemId: ""
        property string itemTitle: ""
        property string itemColor: ""

        function openFor(id: string, button: Item) {
            const item = ServiceList.items[list.indexOfItem(id)]
            if (!item)
                return
            serviceId = ServiceList.openId
            itemId = id
            readItem(item)
            popup(button, 0, button.height)
        }

        function readItem(item: var) {
            itemTitle = item.title
            itemColor = item.color ?? ""
        }

        Connections {
            target: ServiceList
            function onServiceChanged() {
                if (!headerMenu.visible)
                    return
                const item = ServiceList.openId === headerMenu.serviceId
                    ? ServiceList.items[list.indexOfItem(headerMenu.itemId)] : undefined
                if (item)
                    headerMenu.readItem(item)
                else
                    headerMenu.dismiss()
            }
        }

        VMenu {
            id: colorMenu
            objectName: "headerColorMenu"
            title: "Color"
            minimumWidth: 160

            VMenuItem {
                objectName: "headerColorNone"
                text: "None"
                inChoiceList: true
                chosen: headerMenu.itemColor === ""
                onTriggered: ServiceList.setHeaderColor(headerMenu.serviceId, headerMenu.itemId, "")
            }
            Instantiator {
                model: Theme.headerColors
                delegate: VMenuItem {
                    required property var modelData
                    objectName: "headerColor" + modelData.name
                    text: modelData.name
                    swatch: modelData.color
                    inChoiceList: true
                    chosen: headerMenu.itemColor !== "" && Qt.colorEqual(headerMenu.itemColor, modelData.color)
                    onTriggered: ServiceList.setHeaderColor(headerMenu.serviceId, headerMenu.itemId,
                                                            modelData.color.toString())
                }
                onObjectAdded: (index, object) => colorMenu.insertItem(index + 1, object)
                onObjectRemoved: (index, object) => colorMenu.removeItem(object)
            }
        }
        VMenuItem {
            objectName: "headerRename"
            text: "Rename…"
            onTriggered: headerNameDialog.open()
        }
        VMenuItem {
            objectName: "headerRemove"
            text: "Remove from service"
            onTriggered: ServiceList.removeItem(headerMenu.serviceId, headerMenu.itemId)
        }
    }

    NameDialog {
        id: headerNameDialog
        objectName: "headerNameDialog"
        title: "Rename header"
        placeholder: "Header, e.g. Worship"
        initialName: headerMenu.itemTitle
        onChosen: name => ServiceList.renameHeader(headerMenu.serviceId, headerMenu.itemId, name)
    }

    NameDialog {
        id: textEditDialog
        objectName: "textEditDialog"
        title: "Edit text slide"
        placeholder: "Title"
        withBody: true
        property string serviceId: ""
        property string itemId: ""
        function openFor(id: string) {
            const item = ServiceList.items[list.indexOfItem(id)]
            if (!item || item.kind !== "text")
                return
            serviceId = ServiceList.openId
            itemId = id
            initialName = item.title ?? ""
            initialBody = item.body ?? ""
            open()
        }
        onChosen: (name, body) => ServiceList.editText(serviceId, itemId, name, body)
    }

    model: ServiceGridModel {
        id: gridModel
        services: ServiceList
        columns: list.columns
    }

    delegate: gridView ? gridRows : slideRows

    // Each item's header row, the same in every view. A service header has only this row. It has no
    // slides, so it never goes on screen (#410).
    Component {
        id: headerRow
        ItemHeaderRow {
            id: headerItem
            objectName: "gridHeader" + itemIndex
            onBusyChanged: {
                if (busy)
                    list.busyHeader = headerItem
                else if (list.busyHeader === headerItem)
                    list.busyHeader = null
            }
            width: list.width - list.leftMargin - list.rightMargin
            z: arrangementsOpen ? 2 : 0
            live: itemIndex === list.liveItem
            serviceId: ServiceList.openId
            arrangementsOpen: itemId !== "" && list.openArrangementsItemId === itemId
            onArrangementsToggled: id => {
                list.openArrangementsItemId = (list.openArrangementsItemId === id ? "" : id)
            }
            onFocusRestored: list.forceActiveFocus()
            onEditRequested: songId => list.editRequested(songId)
            onReadingEditRequested: itemId => list.readingEditRequested(itemId)
            onTextEditRequested: itemId => textEditDialog.openFor(itemId)
            onSettingsRequested: (itemId, button) => headerMenu.openFor(itemId, button)
        }
    }

    property Component gridRows: DelegateChooser {
        role: "rowType"

        DelegateChoice {
            roleValue: "header"
            delegate: headerRow
        }
        DelegateChoice {
            roleValue: "slides"
            Item {
                id: slideRow
                required property int itemIndex
                required property int firstSlide
                required property var slides
                required property bool lastRow
                width: list.width - list.leftMargin - list.rightMargin
                // 28px matches SlideTile's header.
                height: Math.round(list.tileWidth * 9 / 16) + 28 + list.rowGap + (lastRow ? list.itemGap : 0)

                Row {
                    y: list.rowGap / 2
                    spacing: list.gutter

                    // One tile per column, kept when the row is reused; a short last row
                    // hides the tiles it doesn't need.
                    Repeater {
                        model: list.columns
                        delegate: SlideTile {
                            id: tile
                            required property int index
                            readonly property int slide: slideRow.firstSlide + index
                            readonly property var slideData: slideRow.slides[index]
                            // The slide's index as LiveState counts slides, skipping the disabled ones (#533).
                            readonly property int liveIndex: slideData ? slideData.liveIndex : -1
                            objectName: slideData ? "serviceTile" + slideRow.itemIndex + "_" + slide : ""
                            visible: slideData !== undefined
                            matte: list.matte
                            width: list.tileWidth
                            // A hidden tile keeps what it showed: content can't be unset.
                            Binding on content {
                                when: tile.slideData !== undefined
                                value: tile.slideData ? tile.slideData.content : undefined
                            }
                            groupLabel: slideData ? slideData.groupLabel : ""
                            groupColor: slideData ? slideData.groupColor : ""
                            media: slideData ? slideData.media : false
                            background: slideData ? slideData.background : ({})
                            slideNumber: liveIndex + 1
                            groupStart: slideData ? slideData.groupStart : false
                            slideLabel: slideData ? slideData.label : ({})
                            ownTime: slideData ? slideData.ownTime : ""
                            macro: slideData ? slideData.macro : ({})
                            dimmed: liveIndex < 0
                            isCurrent: slideRow !== null && list.marks(slideRow.itemIndex, liveIndex, list.liveItem, list.liveSlide)
                            isNext: slideRow !== null && list.marks(slideRow.itemIndex, liveIndex, list.nextItem, list.nextSlide)
                            isSelected: (slideRow !== null && slideRow.itemIndex === list.pickedItem && liveIndex === 0)
                                || deleteTarget.picked || inSelection
                            inSelection: list.selection.revision >= 0 && list.selection.contains(slideData?.songId ?? "", slideData?.slideKey ?? "")
                            onClicked: modifiers => list.tileClicked(slideRow.itemIndex, tile.slide, tile.slideData, deleteTarget, modifiers)
                            dropHighlighted: mediaDrop.containsDrag

                            DeleteTarget {
                                id: deleteTarget
                                anchors.fill: parent
                                key: list.deleteKeyOf(tile.slideData)
                                onRequested: list.slideDeleteRequested(slideRow.itemIndex, tile.slideData, tile)
                            }
                            MenuTarget {
                                anchors.fill: parent
                                key: tile.slideData ? list.menuKeyOf(slideRow.itemIndex, tile.slide) : ""
                                alsoMarked: list.selectionMenuOpen && tile.inSelection
                                markInset: tile.borderWidth
                                markRadius: Theme.radiusMd - markInset
                                menu: () => list.slideMenuFor(slideRow.itemIndex, tile.slideData, tile)
                            }

                            // Accepts an image or video from the media bin as the background set on
                            // a song slide itself (#513). Other library items can't be backgrounds.
                            DropArea {
                                id: mediaDrop
                                anchors.fill: parent
                                enabled: tile.slideData ? tile.slideData.slideKey !== "" : false
                                keys: ["application/x-visualis-library-item"]   // LibraryDrag's
                                onContainsDragChanged: {
                                    if (containsDrag)
                                        list.dropTile = tile
                                    else if (list.dropTile === tile)
                                        list.dropTile = null
                                }
                                function assetOf(source: var): string {
                                    const media = source as MediaDrag
                                    return media && (media.kind === "image" || media.kind === "video") ? media.assetId : ""
                                }
                                onEntered: drag => drag.accepted = assetOf(drag.source) !== ""
                                onDropped: drop => {
                                    const asset = assetOf(drop.source)
                                    if (asset === "")
                                        return
                                    list.slideBackgroundDropped(tile.slideData.songId, tile.slideData.slideKey, asset)
                                    drop.accept()
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // The list and text views show one slide per row.
    property Component slideRows: DelegateChooser {
        role: "rowType"

        DelegateChoice {
            roleValue: "header"
            delegate: headerRow
        }

        DelegateChoice {
            roleValue: "slides"
            Item {
                id: slideItem
                required property int itemIndex
                required property int firstSlide
                required property var slides
                required property bool lastRow
                // One slide per row. The model makes a row only for a slide.
                readonly property var slideData: slides[0]
                readonly property int liveIndex: slideData.liveIndex   // as the grid's tile has it
                width: list.width - list.leftMargin - list.rightMargin
                height: slideCard.height + list.rowGap + (lastRow ? list.itemGap : 0)

                ServiceSlideRow {
                    id: slideCard
                    objectName: (thumbnail ? "serviceListRow" : "serviceTextRow") + slideItem.itemIndex + "_" + slideItem.firstSlide
                    y: list.rowGap / 2
                    width: parent.width
                    height: implicitHeight
                    thumbnail: list.thumbnails
                    content: slideItem.slideData.content
                    media: slideItem.slideData.media
                    background: slideItem.slideData.background
                    text: slideItem.slideData.text
                    groupLabel: slideItem.slideData.groupLabel
                    groupColor: slideItem.slideData.groupColor
                    groupStart: slideItem.slideData.groupStart
                    slideLabel: slideItem.slideData.label
                    ownTime: slideItem.slideData.ownTime
                    macro: slideItem.slideData.macro
                    slideNumber: slideItem.liveIndex + 1
                    dimmed: slideItem.liveIndex < 0
                    isCurrent: list.marks(slideItem.itemIndex, slideItem.liveIndex, list.liveItem, list.liveSlide)
                    isNext: list.marks(slideItem.itemIndex, slideItem.liveIndex, list.nextItem, list.nextSlide)
                    isSelected: (slideItem.itemIndex === list.pickedItem && slideItem.liveIndex === 0)
                        || slideDeleteTarget.picked || inSelection
                    inSelection: list.selection.revision >= 0 && list.selection.contains(slideItem.slideData.songId, slideItem.slideData.slideKey)
                    onClicked: modifiers => list.tileClicked(slideItem.itemIndex, slideItem.firstSlide, slideItem.slideData, slideDeleteTarget, modifiers)

                    DeleteTarget {
                        id: slideDeleteTarget
                        anchors.fill: parent
                        key: list.deleteKeyOf(slideItem.slideData)
                        onRequested: list.slideDeleteRequested(slideItem.itemIndex, slideItem.slideData, slideCard)
                    }
                    MenuTarget {
                        anchors.fill: parent
                        key: list.menuKeyOf(slideItem.itemIndex, slideItem.firstSlide)
                        alsoMarked: list.selectionMenuOpen && slideCard.inSelection
                        markInset: slideCard.border.width
                        markRadius: Theme.radiusMd - markInset
                        menu: () => list.slideMenuFor(slideItem.itemIndex, slideItem.slideData, slideCard)
                    }
                }
            }
        }
    }
}
