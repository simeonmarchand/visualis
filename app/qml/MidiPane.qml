pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Settings → MIDI (#380): the MIDI inputs Visualis listens to for cues from Playback or Ableton.
// Picked once per computer. A picked input that disconnects stays listed, and Visualis listens
// to it again when it's back.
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
            model: MidiInputs.inputs

            delegate: RowLayout {
                id: inputRow
                required property var modelData
                Layout.fillWidth: true
                spacing: Theme.sm

                VCheckBox {
                    objectName: "midiInput:" + inputRow.modelData.key
                    Layout.fillWidth: true
                    text: inputRow.modelData.name
                    checked: inputRow.modelData.chosen
                    // Shows what was saved, even if the pick didn't take.
                    onToggled: {
                        MidiInputs.setChosen(inputRow.modelData.key, checked)
                        checked = Qt.binding(() => inputRow.modelData.chosen)
                    }
                }
                Label {
                    visible: inputRow.modelData.chosen && !inputRow.modelData.present
                    text: "Not connected"
                    font: Theme.fontCaption
                    color: Theme.warning
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: "Playback and Ableton can send to Visualis by name. Apps on this Mac can also use the IAC Driver bus: turn it on in Audio MIDI Setup."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }
    }
}
