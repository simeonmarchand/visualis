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

    readonly property int gutter: Theme.md
    readonly property int minTileWidth: 220
    readonly property int columns: Math.max(1, Math.floor((width - leftMargin - rightMargin + gutter) / (minTileWidth + gutter)))
    readonly property int tileWidth: Math.max(1, Math.floor((width - leftMargin - rightMargin + gutter) / columns) - gutter)

    function indexOfItem(id: string): int {
        return id === "" ? -1 : ServiceList.items.findIndex(i => i.id === id)
    }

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

    // An item the operator picks comes into view: its header, or the live slide when it's the
    // live item. A pick always counts, even of the item already selected.
    Connections {
        target: ServiceList
        function onItemPicked(index: int) {
            if (index >= 0 && index === list.liveItem)
                list.reveal(list.liveItem, list.liveSlide)
            else if (index >= 0)
                list.reveal(index, -1)
        }
    }

    // Every live change brings the live slide into view, however the operator scrolled or
    // picked before (#184).
    onLiveItemChanged: scrollToLive()
    onLiveSlideChanged: scrollToLive()
    function scrollToLive() {
        if (liveItem < 0)
            return
        reveal(liveItem, liveSlide)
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

    function tileClicked(itemIndex: int, slide: int) {
        list.forceActiveFocus()   // out of any text field, so keys drive slides again
        if (itemIndex === liveItem)
            Commands.run("goto_slide", slide)
        else
            ServiceList.goLive(itemIndex, slide)
    }

    // A header's settings (#412): its color from the group palette, Rename and Remove. The
    // text on each color reaches 4.5:1 with Theme.textOn.
    readonly property var headerPalette: [
        { name: "Gray", color: Theme.groupNone },
        { name: "Blue", color: Theme.groupVerse },
        { name: "Red", color: Theme.groupChorus },
        { name: "Green", color: Theme.groupPreChorus },
        { name: "Purple", color: Theme.groupBridge },
        { name: "Orange", color: Theme.groupMisc }
    ]

    component HeaderMenuItem: MenuItem {
        id: menuItem
        // A color item: its swatch, and whether it's the header's color. Not `checkable`, which
        // would break the `checked` binding at the first click.
        property bool inColorList: false
        property bool hasSwatch: false
        property color swatch: "transparent"
        property bool chosen: false
        implicitWidth: 200
        implicitHeight: 28
        leftPadding: Theme.sm + 2
        rightPadding: Theme.sm + 2
        topPadding: 0
        bottomPadding: 0
        font: Theme.fontBody
        opacity: enabled ? 1.0 : Theme.disabledOpacity

        arrow: VIcon {
            x: menuItem.width - width - Theme.sm
            y: (menuItem.height - height) / 2
            visible: menuItem.subMenu !== null
            name: "chevron-right"
            size: 13
            color: menuItem.highlighted ? Theme.textPrimary : Theme.textSecondary
        }

        indicator: VIcon {
            x: Theme.sm
            y: (menuItem.height - height) / 2
            visible: menuItem.chosen
            name: "check"
            size: 13
            color: Theme.accent
        }

        contentItem: Row {
            leftPadding: menuItem.inColorList ? 18 : 0
            spacing: Theme.sm

            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                visible: menuItem.hasSwatch
                width: 14
                height: 14
                radius: 3
                color: menuItem.swatch
                border.width: 1
                border.color: Theme.borderDefault
            }
            Text {
                height: menuItem.availableHeight
                text: menuItem.text
                font: menuItem.font
                color: !menuItem.enabled ? Theme.textTertiary : (menuItem.highlighted ? Theme.textPrimary : Theme.textSecondary)
                verticalAlignment: Text.AlignVCenter
            }
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: menuItem.highlighted ? Theme.bgSurfaceHover : "transparent"
        }
    }

    VMenu {
        id: headerMenu
        objectName: "headerMenu"
        minimumWidth: 200
        // The header it opened for, read once: the service may change while it's up.
        property string itemId: ""
        property string itemTitle: ""
        property string itemColor: ""
        delegate: HeaderMenuItem {}

        function openFor(id: string, button: Item) {
            const item = ServiceList.items[list.indexOfItem(id)]
            if (!item)
                return
            itemId = id
            itemTitle = item.title
            itemColor = item.color ?? ""
            popup(button, 0, button.height)
        }

        VMenu {
            id: colorMenu
            objectName: "headerColorMenu"
            title: "Color"
            minimumWidth: 160

            HeaderMenuItem {
                objectName: "headerColorNone"
                text: "None"
                inColorList: true
                chosen: headerMenu.itemColor === ""
                onTriggered: ServiceList.setHeaderColor(ServiceList.openId, headerMenu.itemId, "")
            }
            Instantiator {
                model: list.headerPalette
                delegate: HeaderMenuItem {
                    required property var modelData
                    objectName: "headerColor" + modelData.name
                    text: modelData.name
                    inColorList: true
                    hasSwatch: true
                    swatch: modelData.color
                    // Compared as text: the stored color is upper case.
                    chosen: headerMenu.itemColor.toUpperCase() === modelData.color.toString().toUpperCase()
                    onTriggered: ServiceList.setHeaderColor(ServiceList.openId, headerMenu.itemId,
                                                            modelData.color.toString())
                }
                onObjectAdded: (index, object) => colorMenu.insertItem(index + 1, object)
                onObjectRemoved: (index, object) => colorMenu.removeItem(object)
            }
        }
        HeaderMenuItem {
            objectName: "headerRename"
            text: "Rename…"
            onTriggered: headerNameDialog.open()
        }
        HeaderMenuItem {
            objectName: "headerRemove"
            text: "Remove from service"
            onTriggered: ServiceList.removeItem(ServiceList.openId, headerMenu.itemId)
        }
    }

    NameDialog {
        id: headerNameDialog
        objectName: "headerNameDialog"
        title: "Rename header"
        placeholder: "Header, e.g. Worship"
        initialName: headerMenu.itemTitle
        onChosen: name => ServiceList.renameHeader(ServiceList.openId, headerMenu.itemId, name)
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
                objectName: "gridHeader" + itemIndex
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
                onSettingsRequested: (itemId, button) => headerMenu.openFor(itemId, button)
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
                            groupStart: slideData ? slideData.groupStart : false
                            isCurrent: slideRow !== null && slideRow.itemIndex === list.liveItem && slide === list.liveSlide
                            isNext: slideRow !== null && slideRow.itemIndex === list.nextItem && slide === list.nextSlide
                            onClicked: list.tileClicked(slideRow.itemIndex, tile.slide)
                        }
                    }
                }
            }
        }
    }
}
