import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The menu item that VMenu draws (#412). It looks like a ServiceMenu item. A checked item shows
// a check, and a submenu item shows an arrow. A color item shows its `swatch`. When `inChoiceList`
// is true, `chosen` marks the current choice without making the item checkable. A checkable item
// toggles `checked` on click, so picking the current choice again would clear its mark.
MenuItem {
    id: menuItem

    property color swatch: "transparent"
    property bool inChoiceList: false
    property bool chosen: false
    readonly property bool hasSwatch: swatch.a > 0
    readonly property bool hasCheckGutter: checkable || inChoiceList
    readonly property bool showsCheck: checkable ? checked : chosen

    // Wide enough for the whole label, so the VMenu can grow to fit it.
    implicitWidth: leftPadding + row.leftPadding + (hasSwatch ? swatchBox.width + row.spacing : 0)
                   + label.implicitWidth + row.rightPadding + rightPadding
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
        id: row
        leftPadding: menuItem.hasCheckGutter ? 18 : 0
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
