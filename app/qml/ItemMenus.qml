pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The menus for the items of the open service (#570). Main has one of these, and the sidebar and Show both open it,
// so an item has the same menu in both places.
Item {
    id: menus

    readonly property alias actions: itemActions
    readonly property alias itemMenu: itemMenu
    readonly property alias resolveMenu: resolveMenu
    readonly property alias headerMenu: headerMenu
    readonly property alias addMenu: addMenu

    // Returns the menu for `item`, which the sidebar has just selected.
    function menuForSelected(item: var): VMenu {
        return item.kind === "header" ? menus.headerMenu : item.songPlaceholder ? menus.resolveMenu : menus.itemMenu
    }

    // Returns the menu for `item` from its header in Show, which doesn't select it. `gridHeader` is as in ItemMenu.
    function menuForHeader(item: var, gridHeader: var): VMenu {
        const menu = menus.menuForSelected(item) as ServiceMenu
        menu.forItemId = item.id
        if (menu === menus.itemMenu)
            menus.itemMenu.gridHeader = gridHeader
        return menu
    }

    ItemActions { id: itemActions }
    ItemMenu {
        id: itemMenu
        actions: itemActions
    }
    ResolveMenu {
        id: resolveMenu
        actions: itemActions
    }
    HeaderMenu {
        id: headerMenu
        actions: itemActions
    }
    AddItemMenu {
        id: addMenu
        objectName: "addMenu"
        actions: itemActions
    }
}
