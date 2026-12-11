pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// A menu whose actions target the service (and, when `forItem` is set, the selected item)
// that was open when it opened (#130), or the service `forServiceId` names, for a sidebar row
// (#157). Target ids come only from `onAboutToShow`; while the menu is up, `serviceChanged`
// refreshes the captured item's row by id so `canRelink` and checkmarks stay current, and the
// menu closes if the open service or selected item changes.
Menu {
    id: menu

    property bool forItem: false
    // Set just before popping up for a service row; cleared when the menu closes.
    property string forServiceId: ""

    property string serviceId: ""
    property string serviceTitle: ""
    property bool serviceImported: false
    property string serviceBackgroundId: ""
    property string itemId: ""
    property var item: null
    property bool shownForOpen: false
    // ServiceList edits only the open service, so most actions need this.
    readonly property bool serviceIsOpen: serviceId !== "" && serviceId === ServiceList.openId
    // Used by a library row's "Add to service" item (#263). With no service open, the item is
    // disabled and shows why.
    readonly property string addToServiceText: serviceId !== "" ? "Add to service"
                                                                : "Add to service (open a service first)"

    padding: Theme.xs

    // While it's up, it holds the output keys: Esc closes it and doesn't also clear the screen
    // (#283).
    CountsAsOpen { open: menu.visible }

    background: Rectangle {
        implicitWidth: 210
        radius: Theme.radiusMd
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault
    }

    delegate: MenuItem {
        id: menuItem
        implicitWidth: 200
        implicitHeight: 28
        leftPadding: Theme.sm + 2
        rightPadding: Theme.sm + 2
        topPadding: 0
        bottomPadding: 0
        font: Theme.fontBody
        opacity: enabled ? 1.0 : Theme.disabledOpacity

        arrow: VIcon {
            x: menuItem.width - width - Theme.sm
            y: (menuItem.height - height) / 2
            visible: menuItem.subMenu !== null
            name: "chevron-right"
            size: 13
            color: !menuItem.enabled ? Theme.textTertiary : (menuItem.highlighted ? Theme.textPrimary : Theme.textSecondary)
        }

        indicator: VIcon {
            x: Theme.sm
            y: (menuItem.height - height) / 2
            visible: menuItem.checkable && menuItem.checked
            name: "check"
            size: 13
            color: Theme.accent
        }

        contentItem: Text {
            leftPadding: menuItem.checkable ? 18 : 0
            rightPadding: menuItem.subMenu !== null ? 18 : 0
            text: menuItem.text
            font: menuItem.font
            color: !menuItem.enabled ? Theme.textTertiary : (menuItem.highlighted ? Theme.textPrimary : Theme.textSecondary)
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: menuItem.highlighted ? Theme.bgSurfaceHover : "transparent"
        }
    }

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

    function serviceTitleOf(id: string): string {
        const services = ServiceList.services
        for (let i = 0; i < services.length; ++i) {
            if (services[i].id === id)
                return services[i].title
        }
        return ""
    }

    onAboutToShow: {
        const id = menu.forServiceId !== "" ? menu.forServiceId : ServiceList.openId
        const open = id === ServiceList.openId
        menu.serviceId = id
        menu.shownForOpen = open
        menu.serviceTitle = open ? ServiceList.openTitle : menu.serviceTitleOf(id)
        menu.serviceImported = open && ServiceList.openImported
        menu.serviceBackgroundId = open ? ServiceList.serviceBackgroundId : ""
        if (menu.forItem) {
            const current = ServiceList.items[ServiceList.selectedIndex] ?? null
            menu.item = current
            menu.itemId = current ? current.id : ""
        } else {
            menu.item = null
            menu.itemId = ""
        }
    }

    onClosed: menu.forServiceId = ""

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
