pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The menu of a service item (#570). It opens in the sidebar, on the item's header in Show, and on the item's slides
// in Show if they aren't song slides. An unresolved song has ResolveMenu instead, and a service header has HeaderMenu.
ServiceMenu {
    id: itemMenu
    forItem: true

    required property ItemActions actions
    // For a header in Show, this is the header's state, as {collapsed, slideCount}. Otherwise it's null. When it's
    // set, the menu also has the commands of the header's buttons.
    property var gridHeader: null
    // For a slide, this is the slide from ShowView.itemSlides(). Otherwise it's null. The slide's only settings of its own
    // are its time and macro, so the menu has those. Of the item's settings, it has only those that change how the slide
    // looks or runs.
    property var slides: null
    readonly property bool onSlide: slides !== null
    readonly property string kind: item?.kind ?? ""
    // Whether the item can have missing media, either its own file or its own background.
    readonly property bool takesMedia: (item?.canHaveBackground ?? false) || (item?.canTakeMedia ?? false)

    signal editRequested(string songId)
    signal readingEditRequested(string itemId)
    signal arrangementsToggled(string itemId)

    VMenuItem {
        objectName: "editItem"
        text: "Edit…"
        offered: (itemMenu.gridHeader !== null || itemMenu.onSlide)
                 && ((itemMenu.item?.songId ?? "") !== "" || itemMenu.kind === "scripture")
        onTriggered: {
            if (itemMenu.kind === "scripture")
                itemMenu.readingEditRequested(itemMenu.itemId)
            else
                itemMenu.editRequested(itemMenu.item.songId)
        }
    }
    VMenuItem {
        objectName: "editTextItem"
        text: "Edit text…"
        offered: itemMenu.kind === "text"
        onTriggered: itemMenu.actions.editText(itemMenu.serviceId, itemMenu.item)
    }
    VMenuItem {
        objectName: "itemArrangements"
        text: "Arrangements"
        offered: itemMenu.gridHeader !== null && (itemMenu.item?.songId ?? "") !== ""
        onTriggered: itemMenu.arrangementsToggled(itemMenu.itemId)
    }
    VMenuItem {
        objectName: "itemCollapse"
        text: itemMenu.gridHeader?.collapsed ? "Show its slides" : "Hide its slides"
        offered: (itemMenu.gridHeader?.slideCount ?? 0) > 0
        onTriggered: ServiceList.setCollapsed(itemMenu.itemId, !itemMenu.gridHeader.collapsed)
    }
    VMenuSeparator {}
    ItemTemplateMenu {
        objectName: "itemTemplateMenu"
        offered: !["media", "presentation"].includes(itemMenu.kind)   // those draw without a template
        serviceId: itemMenu.serviceId
        item: itemMenu.item
        noneObjectName: "itemTemplateOwn"
        entryObjectNamePrefix: "itemTemplate_"
    }
    // Overrides which outputs show a lower-third item (#387).
    VMenu {
        id: lowerThirdRouteMenu
        objectName: "itemLowerThirdRouteMenu"
        title: "Show on"
        // Only a text item can use a lower-third template.
        offered: !itemMenu.onSlide && (itemMenu.kind === "text" || (itemMenu.item?.usesLowerThird ?? false))
        enabled: itemMenu.item?.usesLowerThird ?? false
        readonly property string chosen: itemMenu.item?.lowerThirdRoute ?? ""
        readonly property string templateLabel: {
            switch (itemMenu.item?.templateLowerThirdRoute ?? "both") {
            case "main": return "Main screen"
            case "livestream": return "Livestream"
            default: return "Both"
            }
        }
        VMenuItem {
            objectName: "itemRouteDefault"
            text: "Template's default (" + lowerThirdRouteMenu.templateLabel + ")"
            inChoiceList: true
            chosen: lowerThirdRouteMenu.chosen === ""
            enabled: itemMenu.itemId !== ""
            onTriggered: ServiceList.setItemLowerThirdRoute(itemMenu.serviceId, itemMenu.itemId, "")
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "itemRoute_both"
            text: "Both (Main & Livestream)"
            inChoiceList: true
            chosen: lowerThirdRouteMenu.chosen === "both"
            enabled: itemMenu.itemId !== ""
            onTriggered: ServiceList.setItemLowerThirdRoute(itemMenu.serviceId, itemMenu.itemId, "both")
        }
        VMenuItem {
            objectName: "itemRoute_main"
            text: "Main screen only"
            inChoiceList: true
            chosen: lowerThirdRouteMenu.chosen === "main"
            enabled: itemMenu.itemId !== ""
            onTriggered: ServiceList.setItemLowerThirdRoute(itemMenu.serviceId, itemMenu.itemId, "main")
        }
        VMenuItem {
            objectName: "itemRoute_livestream"
            text: "Livestream only"
            inChoiceList: true
            chosen: lowerThirdRouteMenu.chosen === "livestream"
            enabled: itemMenu.itemId !== ""
            onTriggered: ServiceList.setItemLowerThirdRoute(itemMenu.serviceId, itemMenu.itemId, "livestream")
        }
    }
    ItemReferenceMenu {
        objectName: "itemReferenceMenu"
        serviceId: itemMenu.serviceId
        item: itemMenu.item
        noneObjectName: "itemReferenceOwn"
        entryObjectNamePrefix: "itemReference_"
    }
    VMenuItem {
        objectName: "itemBackground"
        text: "Background…"
        offered: itemMenu.item?.canHaveBackground ?? false
        onTriggered: itemMenu.actions.pickBackground(itemMenu.serviceId, itemMenu.item)
    }
    VMenuItem {
        objectName: "chooseItemMedia"
        text: "Choose media…"
        offered: itemMenu.item?.canTakeMedia ?? false
        onTriggered: itemMenu.actions.pickMedia(itemMenu.serviceId, itemMenu.item)
    }
    VMenuItem {
        objectName: "clearItemMedia"
        text: "Clear media"
        // Only an item from a plan stays in the service without its file (#622).
        offered: !itemMenu.onSlide && ((itemMenu.item?.canClearMedia ?? false)
                 || ((itemMenu.item?.canTakeMedia ?? false) && itemMenu.item.mediaId === ""))
        enabled: itemMenu.item?.canClearMedia ?? false
        onTriggered: {
            const serviceId = itemMenu.serviceId
            const itemId = itemMenu.itemId
            itemMenu.actions.clearItemFile(itemMenu.item, () => ServiceList.clearItemMedia(serviceId, itemId))
        }
    }
    // The length that the stage's Item time box counts against (#562).
    VMenuItem {
        objectName: "itemPlannedLength"
        text: "Planned length…"
        offered: !itemMenu.onSlide
        enabled: itemMenu.item !== null
        onTriggered: itemMenu.actions.askPlannedLength(itemMenu.serviceId, itemMenu.item)
    }
    // Advances the item through its slides automatically (#377).
    VMenuItem {
        objectName: "itemSlideTimer"
        text: "Slide timer…"
        enabled: itemMenu.item !== null
        onTriggered: itemMenu.actions.askSlideTimer(itemMenu.serviceId, itemMenu.item)
    }
    VMenuSeparator {}
    SlideTimeItem {
        objectName: "itemSlideTime"
        besideTimer: true
        actions: itemMenu.actions
        target: itemMenu.slides
    }
    SlideMacroMenu {
        objectName: "itemSlideMacro"
        target: itemMenu.slides
        enabled: (target?.keys.length ?? 0) > 0
    }
    // The item's own media is missing or damaged (#100). The operator changes a song's or group's own
    // background in the song editor.
    VMenuSeparator {}
    VMenuItem {
        objectName: "relinkMedia"
        text: "Relink media…"
        offered: !itemMenu.onSlide && itemMenu.takesMedia
        enabled: itemMenu.item?.canRelink ?? false
        onTriggered: {
            const serviceId = itemMenu.serviceId
            const itemId = itemMenu.itemId
            itemMenu.actions.backgroundPicker.pick("", id => ServiceList.relinkItem(serviceId, itemId, id))
        }
    }
    VMenuItem {
        objectName: "removeMissingMedia"
        // An item from a plan stays in the service without its file (#622).
        text: itemMenu.item?.canClearMedia ? "Clear missing media"
              : itemMenu.kind === "media" ? "Remove missing media" : "Remove missing background"
        offered: !itemMenu.onSlide && itemMenu.takesMedia
        enabled: itemMenu.item?.canRelink ?? false
        onTriggered: {
            const serviceId = itemMenu.serviceId
            const itemId = itemMenu.itemId
            const remove = () => ServiceList.removeMissingMedia(serviceId, itemId)
            if (itemMenu.item?.canClearMedia)
                itemMenu.actions.clearItemFile(itemMenu.item, remove)
            else
                remove()
        }
    }
    // Converts the deck again from its file. The item keeps its place and settings (#347).
    VMenuItem {
        objectName: "reimportDeck"
        text: "Re-import deck"
        offered: !itemMenu.onSlide && itemMenu.kind === "presentation"
        enabled: (itemMenu.item?.canReimport ?? false) && !DeckImporter.busy
        onTriggered: DeckImporter.reimportDeck(itemMenu.serviceId, itemMenu.itemId)
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "removeServiceItem"
        text: "Remove from service"
        offered: !itemMenu.onSlide
        shortcutText: itemMenu.deleteKeyText
        enabled: itemMenu.itemId !== ""
        onTriggered: itemMenu.actions.removeItem(itemMenu.serviceId, itemMenu.itemId, itemMenu.item?.title ?? "")
    }
}
