pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// A menu whose actions target the service (and, when `forItem` is set, the selected item)
// that was open when it opened (#130). Target ids come only from `onAboutToShow`; while the
// menu is up, `serviceChanged` refreshes the captured item's row by id so `canRelink` and
// checkmarks stay current, and the menu closes if the open service or selected item changes.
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

    function itemById(id) {
        if (id === "")
            return null
        const items = ServiceList.items
        for (let i = 0; i < items.length; ++i) {
            if (items[i].id === id)
                return items[i]
        }
        return null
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
            menu.serviceTitle = ServiceList.openTitle
            menu.serviceImported = ServiceList.openImported
            menu.serviceBackgroundId = ServiceList.serviceBackgroundId
            if (!menu.forItem)
                return
            if (menu.itemId === "") {
                if (menu.currentSelectedItemId() !== "")
                    menu.dismiss()
                return
            }
            const current = menu.itemById(menu.itemId)
            if (!current) {
                menu.dismiss()
                return
            }
            menu.item = current
            if (menu.currentSelectedItemId() !== menu.itemId)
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
