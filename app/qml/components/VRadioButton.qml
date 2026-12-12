import QtQuick
import QtQuick.Controls

// A radio button with VCheckBox's look in a circle: outlined when unchecked, an accent fill with a white dot
// when checked. Keyboard focus draws a 2px ring: accent, or textPrimary on a checked button.
RadioButton {
    id: radio
    hoverEnabled: true
    font: Theme.fontBody
    spacing: Theme.sm
    padding: Theme.xs
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    indicator: Rectangle {
        implicitWidth: 16
        implicitHeight: 16
        x: radio.mirrored ? radio.width - width - radio.rightPadding : radio.leftPadding
        y: radio.topPadding + (radio.availableHeight - height) / 2
        radius: width / 2
        color: radio.checked ? Theme.accent : Theme.bgPanel
        border.width: radio.visualFocus ? 2 : 1
        border.color: radio.visualFocus ? (radio.checked ? Theme.textPrimary : Theme.accent)
                    : (radio.checked ? Theme.accent
                       : (radio.hovered || radio.pressed ? Theme.textPrimary : Theme.textSecondary))

        Rectangle {
            objectName: "radioButtonDot"
            anchors.centerIn: parent
            visible: radio.checked
            width: 6
            height: 6
            radius: width / 2
            color: Theme.textOnAccent
        }
    }

    contentItem: Text {
        readonly property real indicatorSpace: radio.indicator.width + (radio.text !== "" ? radio.spacing : 0)
        text: radio.text
        font: radio.font
        color: radio.enabled ? Theme.textPrimary : Theme.textTertiary
        verticalAlignment: Text.AlignVCenter
        leftPadding: radio.mirrored ? 0 : indicatorSpace
        rightPadding: radio.mirrored ? indicatorSpace : 0
    }
}
