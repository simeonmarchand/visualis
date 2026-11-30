pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Tabular-numeral numeric stepper with clamped -/+ buttons and optional direct text entry (spec §5).
Rectangle {
    id: root

    property real value: 0
    property real from: 0
    property real to: 100
    property real stepSize: 1
    property int decimals: 0
    property string suffix: ""
    property bool editable: true
    property int buttonFocusPolicy: Qt.NoFocus

    signal valueEdited(real value)

    readonly property real _epsilon: Math.pow(10, -(Math.max(0, decimals) + 3))
    readonly property bool canDecrement: value > from + _epsilon
    readonly property bool canIncrement: value < to - _epsilon

    function clampAndRound(rawValue: real): real {
        const clamped = Math.max(from, Math.min(to, rawValue))
        const factor = Math.pow(10, Math.max(0, decimals))
        return Math.round(clamped * factor) / factor
    }

    function formattedValue(): string {
        return value.toFixed(Math.max(0, decimals)) + suffix
    }

    function stepBy(delta: real): void {
        const next = clampAndRound(value + delta)
        if (Math.abs(next - value) > _epsilon) {
            value = next
            valueEdited(next)
        }
    }

    function commitText(rawText: string): void {
        const parsed = parseFloat(rawText)
        if (isNaN(parsed)) {
            valueInput.text = Qt.binding(() => root.formattedValue())
            return
        }
        const next = clampAndRound(parsed)
        const changed = Math.abs(next - value) > _epsilon
        value = next
        valueInput.text = Qt.binding(() => root.formattedValue())
        if (changed)
            valueEdited(next)
    }

    implicitHeight: 28
    implicitWidth: 118
    radius: Theme.radiusSm
    color: Theme.bgSurface
    border.width: valueInput.activeFocus ? 1.5 : 1
    border.color: valueInput.activeFocus ? Theme.accent : Theme.borderDefault
    opacity: enabled ? 1.0 : 0.45

    Behavior on border.color {
        ColorAnimation {
            duration: Theme.durationFast
            easing.type: Theme.easingType
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 1
        spacing: 0

        AbstractButton {
            id: decBtn
            objectName: "decrementButton"
            Layout.preferredWidth: 26
            Layout.fillHeight: true
            enabled: root.enabled && root.canDecrement
            hoverEnabled: true
            autoRepeat: true
            focusPolicy: root.buttonFocusPolicy
            padding: 0
            onClicked: root.stepBy(-root.stepSize)

            contentItem: Item {
                VIcon {
                    anchors.centerIn: parent
                    name: "minus"
                    size: 12
                    color: decBtn.enabled ? (decBtn.hovered ? Theme.textPrimary : Theme.textSecondary) : Theme.textTertiary
                }
            }

            background: Rectangle {
                radius: Theme.radiusSm - 1
                color: decBtn.down ? Theme.bgSurfacePressed : (decBtn.hovered ? Theme.bgSurfaceHover : "transparent")
            }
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
            Layout.fillWidth: true
            Layout.fillHeight: true
            readOnly: !root.editable
            font: Theme.fontMono
            color: Theme.textPrimary
            selectionColor: Theme.accentMuted
            selectedTextColor: Theme.textPrimary
            horizontalAlignment: TextInput.AlignHCenter
            verticalAlignment: TextInput.AlignVCenter
            selectByMouse: true
            clip: true
            text: root.formattedValue()

            onActiveFocusChanged: {
                if (activeFocus && !readOnly)
                    selectAll()
                else if (!activeFocus)
                    text = Qt.binding(() => root.formattedValue())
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

        AbstractButton {
            id: incBtn
            objectName: "incrementButton"
            Layout.preferredWidth: 26
            Layout.fillHeight: true
            enabled: root.enabled && root.canIncrement
            hoverEnabled: true
            autoRepeat: true
            focusPolicy: root.buttonFocusPolicy
            padding: 0
            onClicked: root.stepBy(root.stepSize)

            contentItem: Item {
                VIcon {
                    anchors.centerIn: parent
                    name: "plus"
                    size: 12
                    color: incBtn.enabled ? (incBtn.hovered ? Theme.textPrimary : Theme.textSecondary) : Theme.textTertiary
                }
            }

            background: Rectangle {
                radius: Theme.radiusSm - 1
                color: incBtn.down ? Theme.bgSurfacePressed : (incBtn.hovered ? Theme.bgSurfaceHover : "transparent")
            }
        }
    }
}
