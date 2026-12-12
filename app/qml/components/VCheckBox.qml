import QtQuick
import QtQuick.Controls

// A check box for dark panels. An unchecked box is outlined. A checked box fills with the accent and shows
// a check. Keyboard focus draws a 2px ring: accent, or textPrimary on a checked box. The unchecked outline
// uses textSecondary, not a border token, so the box keeps 3:1 contrast on panel and surface backgrounds.
CheckBox {
    id: box
    hoverEnabled: true
    font: Theme.fontBody
    spacing: Theme.sm
    padding: Theme.xs
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    indicator: VToggleIndicator {
        objectName: "checkBoxIndicator"
        control: box
        radius: Theme.radiusSm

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
