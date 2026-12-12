import QtQuick
import QtQuick.Templates as T

// The box of a VCheckBox or the circle of a VRadioButton: outlined when unchecked, accent-filled when checked,
// with a 2px focus ring (accent, or textPrimary on a checked control). The control sets the radius and puts
// its mark (a check or a dot) inside.
Rectangle {
    required property T.AbstractButton control

    implicitWidth: 16
    implicitHeight: 16
    x: control.mirrored ? control.width - width - control.rightPadding : control.leftPadding
    y: control.topPadding + (control.availableHeight - height) / 2
    color: control.checked ? Theme.accent : Theme.bgPanel
    border.width: control.visualFocus ? 2 : 1
    border.color: control.visualFocus ? (control.checked ? Theme.textPrimary : Theme.accent)
                : (control.checked ? Theme.accent
                   : (control.hovered || control.pressed ? Theme.textPrimary : Theme.textSecondary))
}
