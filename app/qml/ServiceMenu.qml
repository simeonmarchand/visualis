pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// A menu whose actions target the service (and, when `forItem` is set, the selected item)
// that was open when it opened (#130). Display and actions read only this snapshot, and the
// menu closes if the open service or the selected item changes while it is up.
Menu {
    id: menu

    property bool forItem: false

    property string serviceId: ""
    property string serviceTitle: ""
    property bool serviceImported: false
    property string serviceBackgroundId: ""
    property string itemId: ""
    property var item: null

    function currentSelectedItemId() {
        const current = ServiceList.items[ServiceList.selectedIndex]
        return current ? current.id : ""
    }

    onAboutToShow: {
        menu.serviceId = ServiceList.openId
        menu.serviceTitle = ServiceList.openTitle
        menu.serviceImported = ServiceList.openImported
        menu.serviceBackgroundId = ServiceList.serviceBackgroundId
        if (menu.forItem) {
            const current = ServiceList.items[ServiceList.selectedIndex] ?? null
            menu.item = current
            menu.itemId = current ? current.id : ""
        } else {
            menu.item = null
            menu.itemId = ""
        }
    }

    Connections {
        target: ServiceList
        function onServiceChanged() {
            if (!menu.visible)
                return
            if (ServiceList.openId !== menu.serviceId) {
                menu.dismiss()
                return
            }
            if (menu.forItem && menu.currentSelectedItemId() !== menu.itemId)
                menu.dismiss()
        }
        function onSelectionChanged() {
            if (!menu.visible || !menu.forItem)
                return
            if (menu.currentSelectedItemId() !== menu.itemId)
                menu.dismiss()
        }
    }
}
