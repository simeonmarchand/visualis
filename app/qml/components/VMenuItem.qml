pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The menu item that every VMenu draws (#412, #281). A submenu item shows an arrow, and a color
// item shows its `swatch`. In a list of choices, set `inChoiceList` on each item and `chosen` on
// the current one to show a check. Don't make the item checkable. If the operator picked the
// current choice again, the click would toggle its check off.
MenuItem {
    id: menuItem

    property color swatch: "transparent"
    property bool inChoiceList: false
    property bool chosen: false
    readonly property bool hasSwatch: swatch.a > 0
    // Shown on hover, also while the item is disabled, so it can say why.
    property string toolTip: ""
    // The key that does the same thing as this item, shown at the right edge.
    property string shortcutText: ""
    // When this is false, the menu leaves the item out, because the item never applies to what the menu is for. An
    // item that is only unavailable for now is disabled instead.
    property bool offered: true

    // `clicked` comes before `triggered`, and an item acts on `triggered`.
    onClicked: {
        if (subMenu === null)
            RightClick.choosing()
    }

    // This width fits the whole label, so the VMenu can grow to show it.
    implicitWidth: leftPadding + row.leftPadding + (hasSwatch ? swatchBox.width + row.spacing : 0)
                   + label.implicitWidth + row.rightPadding + rightPadding
                   + (shortcutText !== "" ? shortcut.implicitWidth + Theme.lg : 0)
    implicitHeight: 28
    visible: offered
    // This doesn't use `visible`, which is false until the menu shows. If it did, the items would move under the
    // pointer just after the menu opens.
    height: offered ? implicitHeight : 0
    // The arrow keys skip a disabled item, but they don't skip a hidden one.
    Binding on enabled {
        when: !menuItem.offered
        value: false
    }
    leftPadding: Theme.sm + 2
    rightPadding: Theme.sm + 2
    topPadding: 0
    bottomPadding: 0
    font: Theme.fontBody
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    readonly property color textColor: !enabled ? Theme.textTertiary
                                                : (highlighted ? Theme.textPrimary : Theme.textSecondary)

    arrow: VIcon {
        x: menuItem.width - width - Theme.sm
        y: (menuItem.height - height) / 2
        visible: menuItem.subMenu !== null
        name: "chevron-right"
        size: 13
        color: menuItem.textColor
    }

    indicator: VIcon {
        x: Theme.sm
        y: (menuItem.height - height) / 2
        visible: menuItem.inChoiceList && menuItem.chosen
        name: "check"
        size: 13
        color: Theme.accent
    }

    contentItem: Row {
        id: row
        leftPadding: menuItem.inChoiceList ? 18 : 0
        rightPadding: menuItem.subMenu !== null ? 18 : 0
        spacing: Theme.sm

        Rectangle {
            id: swatchBox
            anchors.verticalCenter: parent.verticalCenter
            visible: menuItem.hasSwatch
            width: 14
            height: 14
            radius: 3
            color: menuItem.swatch
            border.width: 1
            border.color: Theme.borderDefault
        }
        Text {
            id: label
            width: menuItem.availableWidth - row.leftPadding - row.rightPadding
                   - (menuItem.hasSwatch ? swatchBox.width + row.spacing : 0)
                   - (shortcut.visible ? shortcut.width + row.spacing : 0)
            height: menuItem.availableHeight
            text: menuItem.text
            font: menuItem.font
            color: menuItem.textColor
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        Text {
            id: shortcut
            objectName: "menuItemShortcut"
            visible: text !== ""
            height: menuItem.availableHeight
            text: menuItem.shortcutText
            font: menuItem.font
            color: Theme.textTertiary
            verticalAlignment: Text.AlignVCenter
        }
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: menuItem.highlighted ? Theme.bgSurfaceHover : "transparent"
    }

    Loader {
        active: menuItem.toolTip !== ""
        sourceComponent: Item {
            HoverHandler { id: hover }
            VTooltip {
                objectName: "menuItemToolTip"
                visible: hover.hovered
                text: menuItem.toolTip
            }
        }
        anchors.fill: parent
    }
}
