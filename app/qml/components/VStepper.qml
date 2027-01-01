pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Controlled tabular-numeral numeric stepper with clamped -/+ buttons and optional text entry (spec §5).
// Emits valueEdited(next) without mutating `value`, preserving declarative caller bindings.
Rectangle {
    id: root

    property real value: 0
    property real from: 0
    property real to: 100
    property real stepSize: 1
    // The limits for a typed number, when it can mean more than the buttons reach, such as 90 seconds
    // or hour 14.
    property real typedFrom: from
    property real typedTo: to
    property int decimals: 0
    // Pads with leading zeros to this many characters, as the minutes in 10:05 need.
    property int minimumDigits: 1
    property string suffix: ""
    property bool editable: true
    property int buttonFocusPolicy: Qt.NoFocus
    // What VoiceOver reads for the number, such as "Audience mask, left". The buttons add what they do.
    property string accessibleName: ""

    signal valueEdited(real value)
    // Emitted when the number taken differs from the typed text, because the text was past a limit
    // or was not a plain number. `problem` tells the operator so. If valueEdited is also emitted,
    // it comes first.
    signal typedTextChanged(string problem)

    readonly property real _epsilon: Math.pow(10, -(Math.max(0, decimals) + 3))
    readonly property bool canDecrement: value > from + _epsilon
    readonly property bool canIncrement: value < to - _epsilon

    function clampAndRound(rawValue: real, low: real, high: real): real {
        const clamped = Math.max(low, Math.min(high, rawValue))
        const factor = Math.pow(10, Math.max(0, decimals))
        return Math.round(clamped * factor) / factor
    }

    function formattedValue(): string {
        return value.toFixed(Math.max(0, decimals)).padStart(minimumDigits, "0") + suffix
    }

    function _rebindDisplay(): void {
        valueInput.text = Qt.binding(() => root.formattedValue())
    }

    function stepBy(delta: real): void {
        _rebindDisplay()
        const next = clampAndRound(value + delta, from, to)
        if (Math.abs(next - value) > _epsilon)
            valueEdited(next)
    }

    function commitText(rawText: string): void {
        const parsed = parseFloat(rawText)
        _rebindDisplay()
        const next = isNaN(parsed) ? value : clampAndRound(parsed, typedFrom, typedTo)
        if (Math.abs(next - value) > _epsilon)
            valueEdited(next)
        const typed = rawText.trim()
        const unit = suffix.trim()
        const number = unit !== "" && typed.endsWith(unit) ? typed.slice(0, -unit.length).trim() : typed
        // Number("") is 0, so an empty field needs its own check.
        if (number === "" || !(Math.abs(Number(number) - next) <= _epsilon))
            typedTextChanged(typed === "" ? "A number was left empty." : "“" + typed + "” can't be used there.")
    }

    component StepButton: AbstractButton {
        id: stepBtn
        required property string glyph

        Layout.preferredWidth: 26
        Layout.fillHeight: true
        hoverEnabled: true
        autoRepeat: true
        focusPolicy: root.buttonFocusPolicy
        padding: 0

        contentItem: Item {
            VIcon {
                anchors.centerIn: parent
                name: stepBtn.glyph
                size: 12
                color: stepBtn.enabled
                    ? (stepBtn.hovered ? Theme.textPrimary : Theme.textSecondary)
                    : Theme.textTertiary
            }
        }

        background: Rectangle {
            radius: Theme.radiusSm - 1
            color: stepBtn.down
                ? Theme.bgSurfacePressed
                : (stepBtn.hovered ? Theme.bgSurfaceHover : "transparent")
        }
    }

    implicitHeight: 28
    implicitWidth: 118
    radius: Theme.radiusSm
    color: Theme.bgSurface
    border.width: valueInput.activeFocus ? 1.5 : 1
    border.color: valueInput.activeFocus ? Theme.accent : Theme.borderDefault
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    Behavior on border.color {
        ColorAnimation {
            duration: Theme.durationFast
            easing.type: Theme.easing
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0

        StepButton {
            objectName: "decrementButton"
            glyph: "minus"
            Accessible.name: root.accessibleName !== "" ? root.accessibleName + ", decrease" : ""
            enabled: root.enabled && root.canDecrement
            onClicked: root.stepBy(-root.stepSize)
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            Layout.topMargin: 4
            Layout.bottomMargin: 4
            color: Theme.borderSubtle
        }

        TextInput {
            id: valueInput
            objectName: "valueInput"
            Accessible.role: Accessible.EditableText
            Accessible.name: root.accessibleName
            Layout.fillWidth: true
            Layout.fillHeight: true
            readOnly: !root.editable
            activeFocusOnPress: root.editable
            activeFocusOnTab: root.editable
            selectByMouse: root.editable
            font: Theme.fontMono
            color: root.enabled ? Theme.textPrimary : Theme.textTertiary
            selectionColor: Theme.accentMuted
            selectedTextColor: Theme.textPrimary
            horizontalAlignment: TextInput.AlignHCenter
            verticalAlignment: TextInput.AlignVCenter
            clip: true
            text: root.formattedValue()

            Component.onCompleted: TextFieldClicks.acceptRightClicks(valueInput)
            FieldFocus.onActiveChanged: {
                if (FieldFocus.active && root.editable)
                    selectAll()
                else if (!FieldFocus.active)
                    root._rebindDisplay()
            }

            onEditingFinished: root.commitText(text)

            Keys.onUpPressed: root.stepBy(root.stepSize)
            Keys.onDownPressed: root.stepBy(-root.stepSize)
        }

        Rectangle {
            Layout.preferredWidth: 1
            Layout.fillHeight: true
            Layout.topMargin: 4
            Layout.bottomMargin: 4
            color: Theme.borderSubtle
        }

        StepButton {
            objectName: "incrementButton"
            glyph: "plus"
            Accessible.name: root.accessibleName !== "" ? root.accessibleName + ", increase" : ""
            enabled: root.enabled && root.canIncrement
            onClicked: root.stepBy(root.stepSize)
        }
    }
}
