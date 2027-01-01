pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Adds an item to the open service. The sidebar's + button opens this menu. A right-click on empty space also opens
// it (#570), and then it has Add song too. In the sidebar, Add song has its own button beside the +.
ServiceMenu {
    id: addMenu

    required property ItemActions actions
    property bool forSpace: false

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
}
