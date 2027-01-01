pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Makes or imports a service (#262). The Services tab's + button and its empty space open this menu. Show also opens
// it when no service is open, and there the menu can open a service too (#570).
ServiceMenu {
    id: newServiceMenu

    required property ItemActions actions
    property bool offersOpening: false

    VMenuItem {
        objectName: "newServiceItem"
        text: "New service…"
        shortcutText: "\u2318N"
        enabled: SongLibrary.error === ""   // nowhere to keep the service, as for the +
        onTriggered: newServiceMenu.actions.newService()
    }
    VMenuItem {
        objectName: "newServiceImport"
        text: "Import from Planning Center…"
        shortcutText: "\u21E7\u2318I"
        enabled: SongLibrary.error === ""
        onTriggered: newServiceMenu.actions.importFromPlanningCenter()
    }
    VMenuSeparator {}
    OpenServiceMenu { offered: newServiceMenu.offersOpening && hasServices }
}
