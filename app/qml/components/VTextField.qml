import QtQuick
import QtQuick.Controls

// A one-line text field that has an accent border while it has the focus.
TextField {
    id: field
    implicitHeight: 30
    font: Theme.fontBody
    color: Theme.textPrimary
    placeholderTextColor: Theme.textTertiary
    selectionColor: Theme.accentMuted
    selectedTextColor: Theme.textPrimary
    selectByMouse: true
    verticalAlignment: TextInput.AlignVCenter
    leftPadding: Theme.md - 2
    rightPadding: Theme.md - 2

    background: Rectangle {
        radius: Theme.radiusSm
        color: Theme.bgSurface
        border.width: field.activeFocus ? 1.5 : 1
        border.color: field.activeFocus ? Theme.accent : field.hovered ? Theme.borderStrong : Theme.borderDefault
    }
}
