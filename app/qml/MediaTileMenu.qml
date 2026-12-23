pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A media tile's menu. It adds the file to the service (#99) or a playlist (#419), sets how it plays and
// scales, and deletes it. In an open playlist it also moves the file and removes it from the playlist.
ServiceMenu {
    id: tileMenu
    objectName: "mediaTileMenu"

    // Set by the pane.
    property bool inPlaylist: false   // the grid shows a playlist
    property bool canReorder: false   // the grid shows all of the playlist, so places are known
    property int lastPlace: -1        // the last tile's place in the grid

    // Set by popupFor().
    property var file: ({})           // as MediaLibrary.assets has it
    property string mediaTitle: ""    // the file's name without its extension
    property int place: -1            // the tile's place in the grid

    property string assetId: file.id ?? ""
    property bool isVideo: file.kind === "video"

    signal newPlaylistRequested()
    signal moveRequested(int to)
    signal removeRequested()   // from the playlist
    signal deleteRequested()   // from the library

    function popupFor(tileFile: var, title: string, tilePlace: int) {
        file = tileFile
        mediaTitle = title
        place = tilePlace
        addToPlaylist.listFor(tileFile.id)
        popup()
    }

    // An item that shows only in a playlist.
    component PlaylistItem: VMenuItem {
        visible: tileMenu.inPlaylist
        height: visible ? implicitHeight : 0
        inChoiceList: tileMenu.isVideo
    }

    // On a video's menu, every item reserves space for the Play Once checkmark, so the labels
    // line up. The submenus' items use the delegate.
    delegate: VMenuItem { inChoiceList: tileMenu.isVideo }
    VMenuItem {
        objectName: "addMediaToService"
        inChoiceList: tileMenu.isVideo
        text: tileMenu.addToServiceText
        enabled: tileMenu.serviceId !== ""
        onTriggered: ServiceList.addMedia(tileMenu.serviceId, tileMenu.assetId, tileMenu.mediaTitle, -1)
    }
    AddToPlaylistMenu {
        id: addToPlaylist
        objectName: "addToPlaylistMenu"
        onNewPlaylistRequested: tileMenu.newPlaylistRequested()
    }
    // A video background loops unless it's set to play once and hold its last frame (#495).
    VMenuItem {
        objectName: "mediaPlayOnce"
        text: "Play Once"
        visible: tileMenu.isVideo
        height: visible ? implicitHeight : 0   // no gap in an image's menu
        inChoiceList: true
        chosen: tileMenu.file.atEnd === "hold"
        onTriggered: MediaLibrary.setAtEnd(tileMenu.assetId, chosen ? "loop" : "hold")
    }
    // How the file is sized to the output (#420). The Default item says what it currently does for this file.
    VMenu {
        id: scalingMenu
        objectName: "mediaScaling"
        title: "Scaling"
        minimumWidth: 160
        readonly property bool defaultFits: BackgroundPlayer.fillMode !== ""
                                            && BackgroundPlayer.fitsAsset("default", tileMenu.isVideo ? "video" : "image")

        Repeater {
            model: [{ value: "default", text: scalingMenu.defaultFits ? "Default (Fit)" : "Default (Fill)" },
                    { value: "fill", text: "Fill" },
                    { value: "fit", text: "Fit" }]
            delegate: VMenuItem {
                required property var modelData
                objectName: "mediaScaling_" + modelData.value
                text: modelData.text
                inChoiceList: true
                chosen: tileMenu.file.scaling === modelData.value
                onTriggered: MediaLibrary.setScaling(tileMenu.assetId, modelData.value)
            }
        }
    }
    PlaylistItem {
        objectName: "moveMediaEarlier"
        text: "Move Earlier"
        enabled: tileMenu.canReorder && tileMenu.place > 0
        onTriggered: tileMenu.moveRequested(tileMenu.place - 1)
    }
    PlaylistItem {
        objectName: "moveMediaLater"
        text: "Move Later"
        enabled: tileMenu.canReorder && tileMenu.place < tileMenu.lastPlace
        onTriggered: tileMenu.moveRequested(tileMenu.place + 1)
    }
    PlaylistItem {
        objectName: "removeFromPlaylist"
        text: "Remove from Playlist"
        shortcutText: "\u232B"
        onTriggered: tileMenu.removeRequested()
    }
    VMenuItem {
        objectName: "deleteMedia"
        // The label is written in full because the item is below Remove from Playlist, and the operator
        // could confuse the two.
        text: tileMenu.inPlaylist ? "Delete from Library…" : "Delete…"
        shortcutText: tileMenu.inPlaylist ? "" : "\u232B"   // the key's action in this list
        inChoiceList: tileMenu.isVideo
        onTriggered: tileMenu.deleteRequested()
    }
}
