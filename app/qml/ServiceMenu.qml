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

    padding: Theme.xs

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
        opacity: enabled ? 1.0 : 0.45

        arrow: VIcon {
            x: menuItem.width - width - Theme.sm
            y: (menuItem.height - height) / 2
            visible: menuItem.subMenu !== null
            name: "chevron-right"
            size: 13
            color: menuItem.highlighted ? Theme.textPrimary : Theme.textSecondary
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
            color: menuItem.highlighted ? Theme.textPrimary : Theme.textSecondary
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
