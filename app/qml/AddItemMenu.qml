pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Adds an item to the open service. The sidebar's + button opens it. As the menu of empty space (#570), it also has
// Add song, which has its own button beside the +. In Show it also has what the buttons under the grid do.
ServiceMenu {
    id: addMenu
    objectName: "addMenu"

    required property ItemActions actions
    property bool forSpace: false
    property bool inShow: false
    readonly property bool showsGrid: ServiceGridSettings.view === ServiceGridSettings.Grid

    signal smallerRequested()
    signal largerRequested()
    signal viewRequested(int view)

    onClosed: {
        forSpace = false
        inShow = false
    }

    VMenuItem {
        objectName: "addSong"
        text: "Add song"
        offered: addMenu.forSpace
        enabled: addMenu.serviceId !== ""
        onTriggered: addMenu.actions.addSong()
    }
    VMenuItem {
        objectName: "addHeader"
        text: "Header…"
        enabled: addMenu.serviceId !== ""
        onTriggered: addMenu.actions.addHeader(addMenu.serviceId)
    }
    VMenuItem {
        objectName: "addText"
        text: "Text…"
        enabled: addMenu.serviceId !== ""
        onTriggered: addMenu.actions.addText(addMenu.serviceId)
    }
    VMenuItem {
        objectName: "addScripture"
        text: "Scripture…"
        enabled: addMenu.serviceId !== ""
        onTriggered: addMenu.actions.addReading(addMenu.serviceId)
    }
    VMenuItem {
        objectName: "addBlank"
        text: "Blank slide"
        enabled: addMenu.serviceId !== ""
        onTriggered: ServiceList.addText(addMenu.serviceId, "Blank", "")
    }
    VMenuItem {
        objectName: "addPresentation"
        text: "Presentation…"
        enabled: addMenu.serviceId !== "" && !DeckImporter.busy
        onTriggered: addMenu.actions.addPresentation(addMenu.serviceId)
    }
    VMenuItem {
        objectName: "addSlideImages"
        text: "Folder of slide images…"
        enabled: addMenu.serviceId !== "" && !DeckImporter.busy
        onTriggered: addMenu.actions.addSlideImages(addMenu.serviceId)
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "spaceSmaller"
        text: "Smaller thumbnails"
        offered: addMenu.inShow && addMenu.showsGrid
        enabled: ServiceGridSettings.tileWidth > ServiceGridSettings.minTileWidth
        onTriggered: addMenu.smallerRequested()
    }
    VMenuItem {
        objectName: "spaceLarger"
        text: "Larger thumbnails"
        offered: addMenu.inShow && addMenu.showsGrid
        enabled: ServiceGridSettings.tileWidth < ServiceGridSettings.maxTileWidth
        onTriggered: addMenu.largerRequested()
    }
    VMenu {
        objectName: "spaceViewMenu"
        title: "View"
        offered: addMenu.inShow
        minimumWidth: 120

        component ViewItem: VMenuItem {
            required property int view
            inChoiceList: true
            chosen: ServiceGridSettings.view === view
            onTriggered: addMenu.viewRequested(view)
        }
        ViewItem { objectName: "spaceViewGrid"; text: "Grid"; view: ServiceGridSettings.Grid }
        ViewItem { objectName: "spaceViewList"; text: "List"; view: ServiceGridSettings.List }
        ViewItem { objectName: "spaceViewText"; text: "Text"; view: ServiceGridSettings.Text }
    }
}
