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
    property int place: -1            // the tile's place in the grid

    property string assetId: file.id ?? ""
    property string mediaTitle: file.title ?? ""
    property bool isVideo: file.kind === "video"

    signal newPlaylistRequested()
    signal stillLengthRequested()   // a length that the menu doesn't list
    signal moveRequested(int to)
    signal removeRequested()   // from the playlist
    signal deleteRequested()   // from the library

    function popupFor(tileFile: var, tilePlace: int) {
        file = tileFile
        place = tilePlace
        addToPlaylist.listFor(tileFile.id)
        popup()
    }

    // An item that shows only in a playlist.
    component PlaylistItem: VMenuItem {
        visible: tileMenu.inPlaylist
        height: visible ? implicitHeight : 0
    }

    // A submenu that only some kinds of file have. Its item in this menu comes from the delegate.
    component KindMenu: VMenu {
        property bool offered: true
        minimumWidth: 160
    }
    delegate: VMenuItem {
        readonly property KindMenu kindMenu: subMenu as KindMenu
        visible: kindMenu?.offered ?? true
        height: visible ? implicitHeight : 0
    }
    VMenuItem {
        objectName: "addMediaToService"
        text: tileMenu.addToServiceText
        enabled: tileMenu.serviceId !== ""
        onTriggered: ServiceList.addMedia(tileMenu.serviceId, tileMenu.assetId, tileMenu.mediaTitle, -1)
    }
    AddToPlaylistMenu {
        id: addToPlaylist
        objectName: "addToPlaylistMenu"
        onNewPlaylistRequested: tileMenu.newPlaylistRequested()
    }
    // What a video does when it ends (#495). Next goes on through the playlist it was started from (#574).
    KindMenu {
        objectName: "mediaAtEnd"
        title: "When It Ends"
        offered: tileMenu.isVideo

        Repeater {
            model: [{ value: "loop", text: "Loop" },
                    { value: "hold", text: "Hold the Last Frame" },
                    { value: "next", text: "Next in Playlist" }]
            delegate: VMenuItem {
                required property var modelData
                objectName: "mediaAtEnd_" + modelData.value
                text: modelData.text
                inChoiceList: true
                chosen: tileMenu.file.atEnd === modelData.value
                onTriggered: MediaLibrary.setAtEnd(tileMenu.assetId, modelData.value)
            }
        }
    }
    // How long a still stays up before the next file in its playlist (#574).
    KindMenu {
        id: staysUp
        objectName: "mediaStaysUp"
        title: "Stays Up"
        offered: !tileMenu.isVideo
        readonly property int current: tileMenu.file.stillMs ?? 0
        readonly property var choices: [{ ms: 0, text: "Until Replaced" },
                                        { ms: 5000, text: "5 seconds" },
                                        { ms: 10000, text: "10 seconds" },
                                        { ms: 15000, text: "15 seconds" },
                                        { ms: 30000, text: "30 seconds" },
                                        { ms: 60000, text: "1 minute" }]

        Repeater {
            model: staysUp.choices
            delegate: VMenuItem {
                required property var modelData
                objectName: "mediaStaysUp_" + modelData.ms
                text: modelData.text
                inChoiceList: true
                chosen: staysUp.current === modelData.ms
                onTriggered: MediaLibrary.setStillMs([tileMenu.assetId], modelData.ms)
            }
        }
        VMenuItem {
            objectName: "mediaStaysUp_other"
            text: chosen ? "Other (" + tileMenu.file.stillLength + ")…" : "Other…"
            inChoiceList: true
            chosen: !staysUp.choices.some(c => c.ms === staysUp.current)
            onTriggered: tileMenu.stillLengthRequested()
        }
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
        onTriggered: tileMenu.deleteRequested()
    }
}
