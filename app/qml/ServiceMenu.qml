pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// A menu whose actions target the service (and, when `forItem` is set, the selected item)
// that was open when it opened (#130), or the service `forServiceId` names, for a sidebar row
// (#157). `forItemId` names an item that isn't selected, for Show (#570). Target ids come only from
// `onAboutToShow`. While the menu is open, `serviceChanged` refreshes the captured item's row by id, so
// `canRelink` and the checkmarks stay current. The menu closes if the open service changes. It also closes if the
// selected item changes in any way but a slide timer's step (#377).
VMenu {
    id: menu

    property bool forItem: false
    // Set just before popping up for a service row; cleared when the menu closes.
    property string forServiceId: ""
    // Likewise, set just before the menu opens for an item of the open service, whichever item is selected.
    property string forItemId: ""

    property string serviceId: ""
    property string serviceTitle: ""
    property bool serviceImported: false
    property string serviceBackgroundId: ""
    property string itemId: ""
    property var item: null
    property bool shownForOpen: false
    // The selected item as this menu knows it. It starts as the menu's item, and only a slide timer's step
    // moves it on.
    property string selectedId: ""
    // Whether the menu is for the selected item. If so, it closes when another item is selected.
    property bool followsSelection: true
    // The Delete key's sign for the entry that removes the item, or "" while the key acts on something else.
    readonly property string deleteKeyText: itemId !== "" && DeleteKey.picked === "item:" + itemId ? "\u232B" : ""
    readonly property bool serviceIsOpen: serviceId !== "" && serviceId === ServiceList.openId
    // Whether the menu has a service to act on, open or closed (#466).
    readonly property bool forService: serviceId !== ""
    // Used by a library row's "Add to service" item (#263). With no service open, the item is
    // disabled and shows why.
    readonly property string addToServiceText: serviceId !== "" ? "Add to service"
                                                                : "Add to service (open a service first)"

    function currentSelectedItemId(): string {
        const current = ServiceList.items[ServiceList.selectedIndex]
        return current ? current.id : ""
    }

    function itemById(id: string): var {
        if (id === "")
            return null
        const items = ServiceList.items
        for (let i = 0; i < items.length; ++i) {
            if (items[i].id === id)
                return items[i]
        }
        return null
    }

    // The sidebar's row for service `id`: {id, title, date, imported, backgroundId}.
    function serviceRow(id: string): var {
        const services = ServiceList.services
        for (let i = 0; i < services.length; ++i) {
            if (services[i].id === id)
                return services[i]
        }
        return null
    }

    onAboutToShow: {
        const id = menu.forServiceId !== "" ? menu.forServiceId : ServiceList.openId
        const open = id === ServiceList.openId
        menu.serviceId = id
        menu.shownForOpen = open
        menu.readServiceRow()
        if (menu.forItem) {
            menu.followsSelection = menu.forItemId === ""
            const current = menu.followsSelection ? ServiceList.items[ServiceList.selectedIndex] ?? null
                                                  : menu.itemById(menu.forItemId)
            menu.item = current
            menu.itemId = current ? current.id : ""
            menu.selectedId = menu.itemId
        } else {
            menu.item = null
            menu.itemId = ""
        }
    }

    onClosed: {
        menu.forServiceId = ""
        menu.forItemId = ""
    }

    // The captured service's title, Planning Center link and default background, read from
    // its sidebar row.
    function readServiceRow() {
        const row = menu.serviceRow(menu.serviceId)
        menu.serviceTitle = row?.title ?? ""
        menu.serviceImported = row?.imported ?? false
        menu.serviceBackgroundId = row?.backgroundId ?? ""
    }

    Connections {
        target: ServiceList
        function onServiceChanged() {
            if (!menu.visible)
                return
            // A row's menu for a service that wasn't open ignores changes to the open one,
            // until its own service opens: then what it captured is stale.
            if (!menu.shownForOpen) {
                if (ServiceList.openId === menu.serviceId)
                    menu.dismiss()
                return
            }
            if (ServiceList.openId !== menu.serviceId) {
                menu.dismiss()
                return
            }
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
            if (menu.followsSelection && menu.currentSelectedItemId() !== menu.selectedId)
                menu.dismiss()
        }
        function onServicesChanged() {
            if (menu.visible)
                menu.readServiceRow()
        }
        function onSelectionChanged() {
            if (!menu.visible || !menu.forItem || !menu.followsSelection)
                return
            // The menu acts on its own item, so a slide timer's step doesn't close it.
            if (LiveState.inAutoStep())
                menu.selectedId = menu.currentSelectedItemId()
            else if (menu.currentSelectedItemId() !== menu.selectedId)
                menu.dismiss()
        }
    }
}
