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

    // An item that shows only in a playlist. Elsewhere it's disabled too, so the arrow keys pass over it.
    component PlaylistItem: VMenuItem {
        visible: tileMenu.inPlaylist
        enabled: tileMenu.inPlaylist
        height: visible ? implicitHeight : 0
    }

    // A submenu with a few fixed choices. The file's current choice is checked.
    component FixedChoices: VMenu {
        id: fixed
        property var choices: []        // each is {value, text}
        property string current: ""
        property string choicePrefix    // starts each item's object name, before the value
        signal picked(string value)
        minimumWidth: 160

        Repeater {
            model: fixed.choices
            delegate: VMenuItem {
                required property var modelData
                objectName: fixed.choicePrefix + modelData.value
                text: modelData.text
                inChoiceList: true
                chosen: fixed.current === modelData.value
                onTriggered: fixed.picked(modelData.value)
            }
        }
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
    // What a video does when it ends (#495). Next moves to the next file in the playlist it was
    // started from (#574).
    FixedChoices {
        objectName: "mediaAtEnd"
        title: "When It Ends"
        offered: tileMenu.isVideo
        choicePrefix: "mediaAtEnd_"
        choices: [{ value: "loop", text: "Loop" },
                  { value: "hold", text: "Hold the Last Frame" },
                  { value: "next", text: "Next in Playlist" }]
        current: tileMenu.file.atEnd ?? ""
        onPicked: value => MediaLibrary.setAtEnd(tileMenu.assetId, value)
    }
    // How long a still stays up before the next file in its playlist (#574). The ids are milliseconds.
    ChoiceMenu {
        objectName: "mediaStaysUp"
        title: "Stays Up"
        offered: !tileMenu.isVideo
        minimumWidth: 160
        noneText: "Until Replaced"
        noneObjectName: "mediaStaysUp_none"
        entryObjectNamePrefix: "mediaStaysUp_"
        entries: [{ id: "5000", name: "5 seconds" },
                  { id: "10000", name: "10 seconds" },
                  { id: "15000", name: "15 seconds" },
                  { id: "30000", name: "30 seconds" },
                  { id: "60000", name: "1 minute" }]
        chosen: (tileMenu.file.stillMs ?? 0) > 0 ? String(tileMenu.file.stillMs) : ""
        unlistedEntry: ({ id: chosen, name: tileMenu.file.stillLength ?? "" })
        onPicked: entry => MediaLibrary.setStillMs([tileMenu.assetId], Number(entry.id))

        VMenuItem {
            objectName: "mediaStaysUp_other"
            text: "Other…"
            inChoiceList: true
            onTriggered: tileMenu.stillLengthRequested()
        }
    }
    // How the file is sized to the output (#420). The Default item says what it currently does for this file.
    FixedChoices {
        objectName: "mediaScaling"
        title: "Scaling"
        readonly property bool defaultFits: BackgroundPlayer.fillMode !== ""
                                            && BackgroundPlayer.fitsAsset("default", tileMenu.isVideo ? "video" : "image")
        choicePrefix: "mediaScaling_"
        choices: [{ value: "default", text: defaultFits ? "Default (Fit)" : "Default (Fill)" },
                  { value: "fill", text: "Fill" },
                  { value: "fit", text: "Fit" }]
        current: tileMenu.file.scaling ?? ""
        onPicked: value => MediaLibrary.setScaling(tileMenu.assetId, value)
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
