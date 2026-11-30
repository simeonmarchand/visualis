pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Qt.labs.qmlmodels
import Visualis.Ui

// Show mode's whole service (#156): each item's header, then its slides in rows of tiles.
// Rows are recycled (reuseItems), so a long service makes only a screenful of tiles.
// Click a tile to take it live.
ListView {
    id: list
    objectName: "serviceGrid"
    clip: true
    reuseItems: true
    boundsBehavior: Flickable.StopAtBounds
    leftMargin: Theme.md
    rightMargin: Theme.md
    bottomMargin: Theme.md
    ScrollBar.vertical: VScrollBar {}

    signal editRequested(string songId)

    // The live slide, when its item is in the open service; -1 otherwise.
    readonly property int liveItem: LiveState.itemIndex
    readonly property int liveSlide: liveItem >= 0 ? LiveState.slideIndex : -1
    // Where Next goes: on in the live item, then the next item with slides.
    readonly property int nextItem: {
        if (liveItem < 0)
            return -1
        if (liveSlide + 1 < LiveState.slideCount)
            return liveItem
        const items = ServiceList.items
        for (let i = liveItem + 1; i < items.length; ++i) {
            if (items[i].hasSlides)
                return i
        }
        return -1
    }
    readonly property int nextSlide: nextItem < 0 ? -1 : (nextItem === liveItem ? liveSlide + 1 : 0)

    readonly property int gutter: Theme.md
    readonly property int minTileWidth: 220
    readonly property int columns: Math.max(1, Math.floor((width - leftMargin - rightMargin + gutter) / (minTileWidth + gutter)))
    readonly property int tileWidth: Math.max(1, Math.floor((width - leftMargin - rightMargin + gutter) / columns) - gutter)

    // Scrolls so item `itemIndex`'s slide `slide` is in view (its header when collapsed).
    function reveal(itemIndex: int, slide: int) {
        const row = gridModel.rowOf(itemIndex, slide)
        if (row < 0)
            return
        // Rows of two heights: the list's length is a guess from the rows made so far, and
        // a far row can land outside the view until the rows on the way exist. Once laid
        // out, a second pass puts it right.
        positionViewAtIndex(row, ListView.Contain)
        forceLayout()
        positionViewAtIndex(row, ListView.Contain)
    }

    // An item picked in the sidebar comes into view. Only a new index counts: ServiceList
    // announces its selection again after every change to the service. The item that just
    // went live is selected too, and followLive shows its slide instead.
    readonly property int selectedItem: ServiceList.selectedIndex
    onSelectedItemChanged: {
        if (selectedItem >= 0 && selectedItem !== LiveState.itemIndex)
            reveal(selectedItem, -1)
    }

    // The live slide comes into view, unless the operator scrolled within `scrollHold` ms:
    // they're looking ahead, and the view mustn't snatch the list from under them.
    property int scrollHold: 4000
    property double scrolledAt: 0
    onMovementStarted: scrolledAt = Date.now()
    onMovementEnded: scrolledAt = Date.now()
    onLiveItemChanged: followLive()
    onLiveSlideChanged: followLive()
    function followLive() {
        if (liveItem < 0 || moving || Date.now() - scrolledAt < scrollHold)
            return
        reveal(liveItem, liveSlide)
    }

    function tileClicked(itemIndex: int, slide: int) {
        list.forceActiveFocus()   // out of any text field, so keys drive slides again
        if (itemIndex === liveItem)
            Commands.run("goto_slide", slide)
        else
            Commands.run("goto_item", [itemIndex, slide])
    }

    model: ServiceGridModel {
        id: gridModel
        services: ServiceList
        columns: list.columns
    }

    delegate: DelegateChooser {
        role: "rowType"

        DelegateChoice {
            roleValue: "header"
            ItemHeaderRow {
                objectName: "itemHeader" + itemIndex
                width: list.width - list.leftMargin - list.rightMargin
                live: itemIndex === list.liveItem
                onEditRequested: songId => list.editRequested(songId)
            }
        }

        DelegateChoice {
            roleValue: "slides"
            Item {
                id: slideRow
                required property int itemIndex
                required property int firstSlide
                required property var slides
                width: list.width - list.leftMargin - list.rightMargin
                // 28px matches SlideTile's header.
                height: Math.round(list.tileWidth * 9 / 16) + 28 + list.gutter

                Row {
                    y: list.gutter / 2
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
                            objectName: slideData ? "serviceTile" + slideRow.itemIndex + "_" + slide : ""
                            visible: slideData !== undefined
                            width: list.tileWidth
                            // A hidden tile keeps what it showed: content can't be unset.
                            Binding on content {
                                when: tile.slideData !== undefined
                                value: tile.slideData ? tile.slideData.content : undefined
                            }
                            groupLabel: slideData ? slideData.groupLabel : ""
                            groupColor: slideData ? slideData.groupColor : ""
                            slideNumber: slide + 1
                            isCurrent: slideRow.itemIndex === list.liveItem && slide === list.liveSlide
                            isNext: slideRow.itemIndex === list.nextItem && slide === list.nextSlide
                            onClicked: list.tileClicked(slideRow.itemIndex, tile.slide)
                        }
                    }
                }
            }
        }
    }
}
