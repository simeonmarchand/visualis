import QtQuick
import Visualis.Ui

// Time on Screen… in a slide's menu (#602), for slides of a service item.
VMenuItem {
    id: timeItem

    required property ItemActions actions
    // The slides from ShowView.itemSlides(), or null for slides that aren't in a service.
    property var target: null
    // False when the menu can't change the slides and already says why.
    property bool usable: true
    // Whether the menu has the item's Slide timer… too. Otherwise the tooltip says where it is.
    property bool besideTimer: false
    readonly property bool inOneItem: (target?.keys.length ?? 0) > 0

    text: "Time on Screen…"
    offered: target !== null
    enabled: usable && inOneItem && target.item.advanceSeconds > 0
    toolTip: target === null || !usable || enabled ? ""
        : inOneItem ? "This item has no slide timer. Set one first with Slide timer…"
                      + (besideTimer ? " above." : " in the item's menu in the service list.")
        : "The selected slides aren't all in this item."
    onTriggered: actions.askSlideTime(target)
}
