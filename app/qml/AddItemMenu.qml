pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Adds an item to the open service. The sidebar's + button opens it. As the menu of empty space (#570), it also has
// Add Song, which has its own button beside the +.
ServiceMenu {
    id: addMenu

    required property ItemActions actions
    property bool offersSong: false

    VMenuItem {
        objectName: "addSong"
        text: "Add song"
        offered: addMenu.offersSong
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
}
