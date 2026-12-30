pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// One file in the media pane, as a tile of the grid or a row of the list (#575). LibraryTile draws
// both. The operator can do the same things with the file in both.
LibraryTile {
    id: tile

    required property var modelData   // as MediaLibrary.assets has it
    required property int index

    // The pane sets these.
    property string playlistId: ""     // the open playlist; "" for All Media
    property bool isSelected: false
    property bool acceptsMoves: false  // another tile can be dropped here to take this place
    property bool stacked: false       // each line has one tile, so files are above and below each other

    readonly property alias dragging: dragged.dragging
    readonly property bool isLive: modelData.id === LiveState.backgroundId && !LiveState.backgroundCleared

    signal pressed()
    signal picked()   // a click, not a drag
    signal menuRequested()
    signal removeRequested()   // the Delete key
    signal moveRequested(string assetId, int to)

    objectName: "mediaTile" + index
    thumbnail: modelData.thumbnail
    caption: modelData.name
    details: modelData.details
    // Grey while black or the logo is on, like the live slide's border (#577).
    highlight: isLive ? (LiveMark.covered ? Theme.offScreen : Theme.live) : isSelected ? Theme.accent : "transparent"
    note: inCloud.message
    overlays: [
        Rectangle {
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.margins: tile.asRow ? 2 : Theme.xs
            visible: tile.modelData.kind === "video"
            width: 20
            height: 16
            radius: Theme.radiusSm
            color: Theme.scrim
            border.width: 1
            border.color: Theme.borderDefault

            VIcon {
                anchors.centerIn: parent
                name: "video"
                size: 10
                color: Theme.textPrimary
            }
        },
        InCloudMark {
            id: inCloud
            objectName: "inCloudMark"
            anchors.left: parent.left
            anchors.bottom: parent.bottom
            anchors.margins: tile.asRow ? 2 : Theme.xs
            mediaId: tile.modelData.id
            hasTooltip: false
        }
    ]

    // Drags the tile into the service (#99). A drag that has started doesn't count as a
    // click, so dropping media on the service never takes it live.
    MediaDrag {
        id: dragged
        anchors.fill: parent
        assetId: tile.modelData.id
        mediaTitle: tile.modelData.title
        thumbnail: tile.modelData.thumbnail
        kind: tile.modelData.kind
        place: tile.index
        // A row's thumbnail is too small to show the title that the dragged picture has.
        ghostWidth: tile.asRow ? 128 : tile.frame.width
        ghostHeight: tile.asRow ? 72 : tile.frame.height
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: tile.pressed()
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton) {
                tile.menuRequested()
                return
            }
            DeleteKey.pick(deleteTarget)
            tile.picked()
        }
    }
    DeleteTarget {
        id: deleteTarget
        anchors.fill: parent
        // The key includes the playlist, so a click in one list never counts in another.
        key: tile.playlistId !== "" ? "playlistMedia:" + tile.playlistId + ":" + tile.modelData.id
                                    : "media:" + tile.modelData.id
        onRequested: tile.removeRequested()
    }
    // Accepts another tile of the open playlist and moves its file to this tile's place (#419).
    DropArea {
        id: reorderDrop
        objectName: "playlistReorderDrop"
        property int from: -1   // the dragged tile's place
        anchors.fill: parent
        enabled: tile.acceptsMoves
        keys: ["application/x-visualis-library-item"]   // LibraryDrag's
        onEntered: drag => {
            from = (drag.source as MediaDrag)?.place ?? -1
            drag.accepted = from >= 0 && from !== tile.index
        }
        onDropped: drop => {
            tile.moveRequested((drop.source as MediaDrag).assetId, tile.index)
            drop.accept()
        }

        Rectangle {
            objectName: "playlistDropLine"
            // A file that moves later goes after this one. A file that moves earlier goes before it.
            readonly property bool after: reorderDrop.from < tile.index
            visible: reorderDrop.containsDrag
            x: after && !tile.stacked ? parent.width - width : 0
            y: after && tile.stacked ? parent.height - height : 0
            width: tile.stacked ? parent.width : 3
            height: tile.stacked ? 3 : parent.height
            radius: 1.5
            color: Theme.accent
        }
    }
}
