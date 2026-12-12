pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls

// A SpinBox drawn like VStepper: a surface field with -/+ buttons at the ends, mono digits, and an accent
// border while the text has focus. It keeps SpinBox's own typing, keys and textFromValue/valueFromText.
SpinBox {
    id: spin
    implicitHeight: 28
    padding: 1
    font: Theme.fontMono
    hoverEnabled: true
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    component StepIndicator: Rectangle {
        id: step
        // SpinBox disables the indicator at its limit.
        required property bool pressed
        required property bool hovered
        required property string glyph
        y: 1
        implicitWidth: 26
        height: spin.height - 2
        radius: Theme.radiusSm - 1
        color: step.pressed ? Theme.bgSurfacePressed : (step.hovered ? Theme.bgSurfaceHover : "transparent")

        VIcon {
            anchors.centerIn: parent
            name: step.glyph
            size: 12
            color: !step.enabled ? Theme.textTertiary
                 : (step.hovered ? Theme.textPrimary : Theme.textSecondary)
        }
    }

    down.indicator: StepIndicator {
        objectName: "spinDown"
        pressed: spin.down.pressed
        hovered: spin.down.hovered
        glyph: "minus"
        x: spin.mirrored ? spin.width - width - 1 : 1
    }

    up.indicator: StepIndicator {
        objectName: "spinUp"
        pressed: spin.up.pressed
        hovered: spin.up.hovered
        glyph: "plus"
        x: spin.mirrored ? 1 : spin.width - width - 1
    }

    contentItem: TextInput {
        objectName: "spinInput"
        text: spin.displayText
        font: spin.font
        color: spin.enabled ? Theme.textPrimary : Theme.textTertiary
        selectionColor: Theme.accentMuted
        selectedTextColor: Theme.textPrimary
        horizontalAlignment: Qt.AlignHCenter
        verticalAlignment: Qt.AlignVCenter
        leftPadding: Theme.xs
        rightPadding: Theme.xs
        clip: width < implicitWidth
        readOnly: !spin.editable
        validator: spin.validator
        inputMethodHints: spin.inputMethodHints
    }

    background: Rectangle {
        implicitWidth: 118
        radius: Theme.radiusSm
        color: Theme.bgSurface
        border.width: spin.activeFocus ? 1.5 : 1
        border.color: spin.activeFocus ? Theme.accent : Theme.borderDefault
    }
}
