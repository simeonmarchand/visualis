import QtQuick
import QtQuick.Controls

// A check box for dark panels: an outlined box that fills with the accent and shows a check when checked,
// with an accent focus ring. The unchecked outline is textSecondary, not a border token, so the box keeps
// 3:1 contrast on panel and surface backgrounds.
CheckBox {
    id: box
    hoverEnabled: true
    font: Theme.fontBody
    spacing: Theme.sm
    padding: Theme.xs
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    indicator: Rectangle {
        objectName: "checkBoxIndicator"
        implicitWidth: 16
        implicitHeight: 16
        x: box.mirrored ? box.width - width - box.rightPadding : box.leftPadding
        y: box.topPadding + (box.availableHeight - height) / 2
        radius: Theme.radiusSm
        color: box.checked ? Theme.accent : Theme.bgPanel
        border.width: box.visualFocus ? 2 : 1
        // On a checked box an accent ring wouldn't show against the accent fill.
        border.color: box.visualFocus ? (box.checked ? Theme.textPrimary : Theme.accent)
                    : (box.checked ? Theme.accent
                       : (box.hovered || box.pressed ? Theme.textPrimary : Theme.textSecondary))

        VIcon {
            objectName: "checkBoxCheck"
            anchors.centerIn: parent
            visible: box.checked
            name: "check"
            size: 11
            color: Theme.textOnAccent
        }
    }

    contentItem: Text {
        text: box.text
        font: box.font
        color: box.enabled ? Theme.textPrimary : Theme.textTertiary
        verticalAlignment: Text.AlignVCenter
        readonly property real indicatorSpace: box.indicator.width + (box.text !== "" ? box.spacing : 0)
        leftPadding: box.mirrored ? 0 : indicatorSpace
        rightPadding: box.mirrored ? indicatorSpace : 0
    }
}
