pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Lists the slides of the library's selected song or a looked-up passage, in play order
// (#416). Show mode lists a service's items in ServiceGridView instead (#156).
// Each tile renders the slide's content, as the audience output does, under its group's
// color accent and label. Clicking a tile takes it live. The grid marks the live and next slides.
Rectangle {
    id: pane
    required color
    clip: true

    property string title: ""
    property var slides: []
    property string songId: ""   // for Edit…; empty when what's shown isn't a library song
    property bool addable: false   // offers "Add to service" (a passage looked up)
    // Whether what's shown here is what's live, so the live slide is outlined.
    property bool showingLive: false
    property bool arrangementsOpen: false
    required property ShowSelection selection   // Show mode's selection of several slides (#567)
    // The grid's minimum tile width, set by the size control. It isn't saved, so it starts at the
    // default each time.
    property int tileWidth: ServiceGridSettings.defaultTileWidth
    // Counts enabled slides as the tiles are numbered, noting any disabled ones (#533, #534).
    readonly property int liveSlideCount: slides ? slides.filter(s => (s.liveIndex ?? 0) >= 0).length : 0
    readonly property int offSlideCount: slides ? slides.length - liveSlideCount : 0
    readonly property string slideCountText: !slides || slides.length === 0 ? ""
        : (liveSlideCount === 1 ? "1 slide" : liveSlideCount + " slides")
          + (offSlideCount > 0 ? " · " + offSlideCount + " off" : "")

    signal tileClicked(int index)
    // As ServiceGridView's.
    required property var slideMenuFor   // without the item index
    required property ItemActions itemActions
    // The same as ServiceGridView's.
    // The menu of the song or passage shown, for the empty space and for a passage's slides (#570).
    readonly property alias spaceMenu: spaceMenu
    property bool selectionMenuOpen: false
    signal slideDeleteRequested(var slide, Item source)   // the Delete key (#557)
    signal editRequested(string songId)
    signal addRequested()

    // Where the grid lists a song slide, as {slide, row}. The result is {} if the grid doesn't list it.
    function findSlide(songId: string, slideKey: string): var {
        const row = pane.songId === "" ? -1 : slides.findIndex(s => s.songId === songId && s.slideKey === slideKey)
        return row >= 0 ? { slide: slides[row], row: row } : ({})
    }

    function showRow(row: int) {
        grid.positionViewAtIndex(row, GridView.Contain)
    }

    onSongIdChanged: {
        if (songId === "")
            arrangementsOpen = false
    }

    ServiceMenu {
        id: spaceMenu
        objectName: "slideGridMenu"
        VMenuItem {
            objectName: "slideGridEdit"
            text: "Edit…"
            offered: pane.songId !== ""
            onTriggered: pane.editRequested(pane.songId)
        }
        VMenuItem {
            objectName: "slideGridArrangements"
            text: "Arrangements"
            offered: pane.songId !== ""
            onTriggered: pane.arrangementsOpen = !pane.arrangementsOpen
        }
        VMenuItem {
            objectName: "slideGridAdd"
            text: pane.spaceMenu.addToServiceText
            enabled: pane.spaceMenu.serviceId !== ""
            onTriggered: {
                if (pane.addable)
                    pane.addRequested()
                else
                    ServiceList.addSong(pane.songId, -1)
            }
        }
        VMenuSeparator {}
        VMenuItem {
            text: "New service…"
            shortcutText: "\u2318N"
            offered: pane.spaceMenu.serviceId === ""
            enabled: SongLibrary.error === ""
            onTriggered: pane.itemActions.newService()
        }
        OpenServiceMenu { offered: pane.spaceMenu.serviceId === "" && hasServices }
        VMenuSeparator {}
        ThumbnailSizeItem { control: zoomControls }
        ThumbnailSizeItem { control: zoomControls; grows: true }
    }

    // The menu of the empty space when nothing is listed and no service is open.
    NewServiceMenu {
        id: newServiceMenu
        objectName: "slideGridNewServiceMenu"
        actions: pane.itemActions
        offersOpening: true
    }

    implicitWidth: contentLayout.implicitWidth
    implicitHeight: contentLayout.implicitHeight

    ColumnLayout {
        id: contentLayout
        anchors.fill: parent
        spacing: 0

        // Presentation header strip (spec §6.3).
        Item {
            id: headerBar
            Layout.fillWidth: true
            Layout.preferredHeight: 38

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.md
                spacing: Theme.sm

                // Active song/item title: always keeps at least 72px so narrow panes never collapse it.
                Text {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 72
                    Layout.alignment: Qt.AlignVCenter
                    text: pane.title !== "" ? pane.title : "Slides"
                    font: Theme.fontTitle
                    color: pane.title !== "" ? Theme.textPrimary : Theme.textTertiary
                    elide: Text.ElideRight
                }

                // Secondary slide count pill: counts enabled slides as the tiles are numbered, and
                // notes disabled ones (#533, #534). Hides on narrow panes so primary controls stay clear.
                VBadge {
                    visible: pane.slideCountText !== "" && headerBar.width >= 390
                    Layout.alignment: Qt.AlignVCenter
                    tone: "neutral"
                    monospace: true
                    text: pane.slideCountText
                }

                // Compact thumbnail zoom controls: hides only below 290px so title + Edit never overlap.
                ThumbnailSizeControl {
                    id: zoomControls
                    namePrefix: "slide"
                    visible: pane.slides.length > 0 && headerBar.width >= 290
                    Layout.alignment: Qt.AlignVCenter
                    // Uses the service grid's range, so both grids size their tiles the same way.
                    from: ServiceGridSettings.minTileWidth
                    to: ServiceGridSettings.maxTileWidth
                    value: pane.tileWidth
                    onMoved: size => pane.tileWidth = size
                }

                Rectangle {
                    visible: zoomControls.visible && pane.songId !== ""
                    Layout.alignment: Qt.AlignVCenter
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 16
                    color: Theme.borderSubtle
                }

                VButton {
                    objectName: "libraryArrangementsToggle"
                    text: "Arrangements"
                    variant: "ghost"
                    active: pane.arrangementsOpen
                    compact: true
                    iconName: "layers"
                    focusPolicy: Qt.NoFocus
                    visible: pane.songId !== ""
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: pane.arrangementsOpen = !pane.arrangementsOpen
                }

                VButton {
                    objectName: "editSong"
                    text: "Edit…"
                    variant: "ghost"
                    compact: true
                    iconName: "edit"
                    focusPolicy: Qt.NoFocus
                    visible: pane.songId !== ""
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: pane.editRequested(pane.songId)
                }
                VButton {
                    objectName: "addPassageToService"
                    text: "Add to service"
                    variant: "ghost"
                    compact: true
                    iconName: "plus"
                    focusPolicy: Qt.NoFocus
                    visible: pane.addable
                    enabled: ServiceList.openId !== ""
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: pane.addRequested()
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.borderSubtle
            }
        }

        // Inline ProPresenter-style Arrangements drawer (#189).
        ArrangementBar {
            id: libraryArrangementBar
            objectName: "libraryArrangementBar"
            Layout.fillWidth: true
            z: 2
            songId: pane.songId
            open: pane.arrangementsOpen && pane.songId !== ""
            onFocusRestored: pane.forceActiveFocus()
        }

        // Responsive 16:9 slide grid and calm empty state.
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            GridView {
                id: grid
                objectName: "slideGrid"
                anchors.fill: parent
                // The view's own margins, not anchor margins, so the clip leaves room for the live glow.
                leftMargin: Theme.md
                topMargin: Theme.md
                bottomMargin: Theme.xs
                clip: true
                model: pane.slides

                readonly property int gutter: Theme.md
                readonly property int minTileWidth: pane.tileWidth
                readonly property real tileArea: width - leftMargin
                readonly property int columns: Math.max(1, Math.floor(tileArea / (minTileWidth + gutter)))
                cellWidth: Math.max(1, Math.floor(tileArea / columns))
                // 28px matches SlideTile's constant headerHeight.
                cellHeight: Math.round(Math.max(1, cellWidth - gutter) * 9 / 16) + 28 + gutter
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: VScrollBar {}

                // This is behind the tiles, so it covers only the empty space. It has no menu when nothing is listed
                // and a service is open.
                MenuTarget {
                    parent: grid
                    anchors.fill: parent
                    z: -1
                    key: "space:slides"
                    menuFor: () => {
                        pane.forceActiveFocus()   // as in ServiceGridView
                        return pane.songId !== "" || pane.addable ? pane.spaceMenu
                            : ServiceList.openId === "" ? newServiceMenu : null
                    }
                }

                delegate: SlideTile {
                    id: tile
                    required property int index
                    required property var modelData
                    readonly property int liveIndex: modelData.liveIndex ?? index
                    objectName: "slideTile" + index
                    matte: pane.color
                    width: Math.max(1, grid.cellWidth - grid.gutter)
                    content: modelData.content
                    groupLabel: modelData.groupLabel
                    groupColor: modelData.groupColor
                    slideNumber: liveIndex + 1
                    groupStart: modelData.groupStart
                    slideLabel: modelData.label
                    dimmed: liveIndex < 0
                    isCurrent: pane.showingLive && liveIndex >= 0 && liveIndex === LiveState.slideIndex
                    isNext: pane.showingLive && liveIndex >= 0 && liveIndex === LiveState.slideIndex + 1
                    onClicked: modifiers => {
                        pane.forceActiveFocus()   // out of the search field, so keys drive slides again
                        if (pane.selection.clicked(tile.modelData.songId ?? "", tile.modelData.slideKey ?? "", "", tile.index, modifiers))
                            return
                        if (tile.liveIndex >= 0)
                            pane.tileClicked(tile.liveIndex)
                        else
                            DeleteKey.pick(deleteTarget)   // as ServiceGridView's tiles do
                    }
                    inSelection: pane.selection.revision >= 0 && pane.selection.contains(tile.modelData.songId ?? "", tile.modelData.slideKey ?? "")
                    isSelected: deleteTarget.picked || inSelection

                    DeleteTarget {
                        id: deleteTarget
                        anchors.fill: parent
                        key: pane.songId !== "" ? SlidePicks.inShow(tile.modelData.songId, tile.modelData.slideKey) : ""
                        onRequested: pane.slideDeleteRequested(tile.modelData, tile)
                    }
                    MenuTarget {
                        anchors.fill: parent
                        key: "slide:" + pane.songId + ":" + tile.index
                        alsoMarked: pane.selectionMenuOpen && tile.inSelection
                        markInset: tile.borderWidth
                        markRadius: Theme.radiusMd - markInset
                        menuFor: () => {
                            pane.forceActiveFocus()   // as in ServiceGridView
                            return pane.slideMenuFor(tile.modelData, tile)
                        }
                    }
                }
            }

            // Calm, centered Apple-style empty state when no slides are displayed.
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.max(0, Math.min(parent.width - Theme.xl * 2, 320))
                spacing: Theme.sm
                visible: pane.slides.length === 0

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 60
                    Layout.preferredHeight: 60
                    radius: Theme.radiusLg
                    color: Theme.bgSurface
                    border.width: 1
                    border.color: Theme.borderSubtle

                    VIcon {
                        anchors.centerIn: parent
                        name: pane.title !== "" ? "show" : "music"
                        size: 32
                        color: Theme.textTertiary
                    }
                }

                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.xs
                    horizontalAlignment: Text.AlignHCenter
                    text: pane.title !== "" ? "No slides in this item" : "No Song Selected"
                    font: Theme.fontTitle
                    color: Theme.textSecondary
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: pane.title !== ""
                          ? "This item has no slides yet."
                          : "Select a song from the library or an item from the service to view its slides."
                    font: Theme.fontBody
                    color: Theme.textTertiary
                    wrapMode: Text.WordWrap
                }

                VButton {
                    visible: pane.songId !== ""
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: Theme.xs
                    text: "Edit Song…"
                    variant: "primary"
                    compact: true
                    iconName: "edit"
                    focusPolicy: Qt.NoFocus
                    onClicked: pane.editRequested(pane.songId)
                }
            }
        }
    }
}
