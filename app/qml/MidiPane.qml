pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The MIDI pane in Settings (#380) lists the MIDI inputs Visualis listens to for cues from
// Playback or Ableton. The operator chooses them once per computer. A chosen input that
// disconnects stays listed, and Visualis listens to it again when it's back.
ScrollView {
    id: pane
    objectName: "midiPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    ColumnLayout {
        width: pane.availableWidth
        spacing: Theme.md

        VSectionHeader {
            Layout.fillWidth: true
            title: "Inputs"
        }

        VCallout {
            objectName: "midiUnavailable"
            Layout.fillWidth: true
            visible: MidiInputs.unavailableReason !== ""
            compact: true
            tone: "neutral"
            icon: "alert-triangle"
            text: MidiInputs.unavailableReason
            font: Theme.fontCaption
        }

        Repeater {
            // The model is a count, so ticking a box doesn't rebuild the rows and the box keeps
            // the focus. Each row reads its input from the list.
            model: MidiInputs.inputs.length

            delegate: RowLayout {
                id: inputRow
                required property int index
                // Briefly {} while the list shrinks and this row is being removed.
                readonly property var input: MidiInputs.inputs[index] ?? ({})
                Layout.fillWidth: true
                spacing: Theme.sm

                VCheckBox {
                    objectName: "midiInput:" + inputRow.input.key
                    Layout.fillWidth: true
                    text: inputRow.input.name
                    checked: inputRow.input.chosen
                    // Shows what was saved, even if the pick didn't take effect.
                    onToggled: {
                        MidiInputs.setChosen(inputRow.input.key, checked)
                        checked = Qt.binding(() => inputRow.input.chosen)
                    }
                }
                Label {
                    visible: inputRow.input.chosen && !inputRow.input.present
                    text: "Not connected"
                    font: Theme.fontCaption
                    color: Theme.warning
                }
            }
        }

        Label {
            visible: MidiInputs.unavailableReason === ""
            Layout.fillWidth: true
            text: "Playback and Ableton can send to Visualis by name. Apps on this Mac can also use the IAC Driver bus: turn it on in Audio MIDI Setup."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }
    }
}
