pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Makes or imports a service (#262). The Services tab's + button and its empty space open it. Show opens it with no
// service open, and then it can also open one (#570).
ServiceMenu {
    id: newServiceMenu
    objectName: "newServiceMenu"

    property bool offersOpening: false

    signal newServiceRequested()
    signal importRequested()

    onClosed: offersOpening = false

    VMenuItem {
        objectName: "newServiceItem"
        text: "New service…"
        shortcutText: "\u2318N"
        enabled: SongLibrary.error === ""   // nowhere to keep the service, as for the +
        onTriggered: newServiceMenu.newServiceRequested()
    }
    VMenuItem {
        objectName: "newServiceImport"
        text: "Import from Planning Center…"
        shortcutText: "\u21E7\u2318I"
        enabled: SongLibrary.error === ""
        onTriggered: newServiceMenu.importRequested()
    }
    VMenuSeparator {}
    OpenServiceMenu { offered: newServiceMenu.offersOpening && hasServices }
}
