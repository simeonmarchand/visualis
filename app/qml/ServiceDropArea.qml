import QtQuick
import Visualis.Ui

// Accepts what the operator drags onto the open service's list. A song or media item from the library goes in
// at the drop position (#99, #263). A deck, PDF or folder of slide images from Finder also goes in there, as a
// presentation item (#345, #344, #515). An image or video can come from the library or from Finder. Dropped on
// an item that can show it, it becomes that item's file (#622).
DropArea {
    id: area

    // The list's rows, as ServicePane.rows has them, and where they are.
    required property var rows
    required property real rowHeight
    required property real scrollY
    // ServicePane.itemIndexAt, which returns the item index for a list row.
    required property var itemIndexAt

    // What a drop would do now, for the marks in the list. Either the drop inserts what's dragged before row
    // `insertRow`, or it gives the file to the item in row `fileRow`. -1 means that the drop wouldn't do that.
    readonly property int insertRow: target.insertRow
    readonly property int fileRow: target.fileRow

    // A drop gives an item a file. `edit` makes the change.
    signal itemFileDropped(var item, var edit)

    readonly property var noTarget: ({ insertRow: -1, fileRow: -1 })
    property var target: noTarget

    keys: ["application/x-visualis-library-item", "text/uri-list"]   // LibraryDrag's, and files

    function deckIn(urls: list<url>): url {
        return urls.find(u => DeckImporter.canImport(u)) ?? ""
    }

    // One file, because an item shows one.
    function hasMediaFile(urls: list<url>): bool {
        return urls.length === 1 && MediaLibrary.canImport(urls[0])
    }

    function targetFor(drag: var): var {
        const fromLibrary = (drag.source as LibraryDrag) !== null
        const isTile = (drag.source as MediaDrag) !== null
        const isMediaFile = !fromLibrary && hasMediaFile(drag.urls)
        const place = (drag.y + scrollY) / rowHeight
        if (isTile || isMediaFile) {
            const row = Math.floor(place)
            // Near a row's edges, a tile goes in between two items instead.
            const edge = isTile ? 0.25 : 0
            const onItem = place - row >= edge && place - row < 1 - edge
            if (onItem && (rows[row]?.canTakeMedia ?? false))
                return { insertRow: -1, fileRow: row }
        }
        if (isMediaFile)
            return noTarget
        return { insertRow: Math.max(0, Math.min(rows.length, Math.round(place))), fileRow: -1 }
    }

    onEntered: drag => {
        if (!(drag.source as LibraryDrag))
            drag.accepted = hasMediaFile(drag.urls) || (!DeckImporter.busy && deckIn(drag.urls).toString() !== "")
    }
    onPositionChanged: drag => {
        target = targetFor(drag)
        drag.accepted = insertRow >= 0 || fileRow >= 0
    }
    onExited: target = noTarget
    onDropped: drop => {
        const at = targetFor(drop)
        target = noTarget
        const service = ServiceList.openId
        const source = drop.source as LibraryDrag
        if (at.fileRow >= 0) {
            const item = rows[at.fileRow]
            const tile = drop.source as MediaDrag
            const asset = tile?.assetId ?? ""
            const file = tile ? "" : drop.urls[0]
            itemFileDropped(item, tile ? () => ServiceList.fillWithMedia(service, item.id, asset)
                                       : () => ServiceList.importIntoItem(service, item.id, file))
            drop.accept()
        } else if (at.insertRow >= 0) {
            const index = itemIndexAt(at.insertRow)
            if (source) {
                source.addAt(index)
                drop.accept()
            } else if (DeckImporter.importDeck(service, deckIn(drop.urls), index)) {
                drop.accept()
            }
        }
    }
}
