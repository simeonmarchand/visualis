import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The app's menu item, drawn for VMenu (#412). It has ServiceMenu's look: a check for a checked
// item, an arrow for a submenu. A color item shows its `swatch`. `chosen` marks the current
// choice in a list of choices (`inChoiceList`) without making the item checkable: a click would
// toggle `checked` and clear the mark of a choice picked again.
MenuItem {
    id: menuItem

    property color swatch: "transparent"
    property bool inChoiceList: false
    property bool chosen: false
    readonly property bool hasSwatch: swatch.a > 0
    readonly property bool hasCheckGutter: checkable || inChoiceList
    readonly property bool showsCheck: checkable ? checked : chosen

    implicitWidth: 200
    implicitHeight: 28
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
        visible: menuItem.showsCheck
        name: "check"
        size: 13
        color: Theme.accent
    }

    contentItem: Row {
        leftPadding: menuItem.hasCheckGutter ? 18 : 0
        rightPadding: menuItem.subMenu !== null ? 18 : 0
        spacing: Theme.sm

        Rectangle {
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
            width: menuItem.availableWidth - parent.leftPadding - parent.rightPadding
                   - (menuItem.hasSwatch ? 14 + parent.spacing : 0)
            height: menuItem.availableHeight
            text: menuItem.text
            font: menuItem.font
            color: menuItem.textColor
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: menuItem.highlighted ? Theme.bgSurfaceHover : "transparent"
    }
}
