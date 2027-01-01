pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// An imported song with no library song yet: confirm a suggestion, link the song picked
// in the library (search there first), make it from pasted lyrics, or leave a blank slide.
ServiceMenu {
    id: resolveMenu
    forItem: true

    required property ItemActions actions

    Instantiator {
        model: resolveMenu.item?.songPlaceholder ? resolveMenu.item.suggestions : []
        delegate: VMenuItem {
            required property int index
            required property var modelData
            objectName: "resolveSuggestion" + index
            text: "Use \u201c" + modelData.title + "\u201d"
            onTriggered: ServiceList.linkSong(resolveMenu.serviceId, resolveMenu.itemId, modelData.id)
        }
        onObjectAdded: (index, object) => resolveMenu.insertItem(index, object)
        onObjectRemoved: (index, object) => resolveMenu.removeItem(object)
    }
    VMenuItem {
        objectName: "resolveUseLibrarySong"
        text: SongLibrary.selectedTitle !== "" ? "Use library song \u201c" + SongLibrary.selectedTitle + "\u201d"
                                               : "Use library song (pick one in the library first)"
        enabled: resolveMenu.itemId !== "" && SongLibrary.selectedId !== ""
        onTriggered: ServiceList.linkSong(resolveMenu.serviceId, resolveMenu.itemId, SongLibrary.selectedId)
    }
    VMenuItem {
        objectName: "resolvePaste"
        text: "New song from pasted lyrics…"
        enabled: resolveMenu.itemId !== ""
        onTriggered: resolveMenu.actions.pasteSongFor(resolveMenu.serviceId, resolveMenu.item)
    }
    VMenuItem {
        objectName: "resolveLeaveBlank"
        text: "Leave as a blank slide"
        enabled: resolveMenu.itemId !== ""
        onTriggered: ServiceList.leaveBlank(resolveMenu.serviceId, resolveMenu.itemId)
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "removePlaceholderItem"
        text: "Remove from service"
        shortcutText: resolveMenu.followsSelection ? "\u232B" : ""   // as in ItemMenu
        enabled: resolveMenu.itemId !== ""
        onTriggered: resolveMenu.actions.removeItem(resolveMenu.serviceId, resolveMenu.itemId, resolveMenu.item?.title ?? "")
    }
}
