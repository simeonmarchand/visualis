pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The MIDI pane in Settings (#380) lists the MIDI inputs Visualis listens to for cues from
// Playback or Ableton. The operator chooses them once per computer. A chosen input that
// disconnects stays listed, and Visualis listens to it again when it's back. Below them, the
// cue log (#383) lists what each message did, so the operator can trace a missed cue after a service.
ScrollView {
    id: pane
    objectName: "midiPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    VMenu {
        id: inputMenu
        objectName: "midiInputMenu"
        property var input: ({})   // as in MidiInputs.inputs
        VMenuItem {
            objectName: "toggleMidiInputItem"
            text: inputMenu.input.chosen ? "Don't Use" : "Use"
            onTriggered: MidiInputs.setChosen(inputMenu.input.key, !inputMenu.input.chosen)
        }
    }
    VMenu {
        id: cueMenu
        objectName: "midiCueMenu"
        property string copied
        VMenuItem {
            objectName: "copyCueItem"
            text: "Copy"
            onTriggered: Clipboard.copy(cueMenu.copied)
        }
        VMenuItem {
            objectName: "copyAllCuesItem"
            text: "Copy All"
            onTriggered: Clipboard.copy(MidiCueLog.allText())
        }
    }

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
                    MenuTarget {
                        anchors.fill: parent
                        key: "midiInput:" + inputRow.input.key
                        menuFor: () => {
                            inputMenu.input = inputRow.input
                            return inputMenu
                        }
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

        VSectionHeader {
            Layout.fillWidth: true
            Layout.topMargin: Theme.md
            title: "Cue log"
        }

        Label {
            Layout.fillWidth: true
            text: cueLog.count === 0
                  ? "No MIDI has come in since Visualis started."
                  : "Newest first, since Visualis started. The app log keeps the commands cues ran."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        ListView {
            id: cueLog
            objectName: "midiCueLog"
            Layout.fillWidth: true
            Layout.preferredHeight: 240
            visible: count > 0
            clip: true
            model: MidiCueLog
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: VScrollBar {}

            // The time column fits the widest time at the current font size.
            TextMetrics {
                id: timeWidth
                font: Theme.fontMonoCaption
                text: "00:00:00"
            }

            delegate: Item {
                id: entry
                required property int index
                required property string time
                required property string input
                required property string message
                required property string result
                required property int outcome
                required property int serial
                objectName: "midiCueLogEntry" + index
                width: ListView.view.width
                height: columns.implicitHeight

                RowLayout {
                    id: columns
                    anchors.fill: parent
                    spacing: Theme.sm

                    Label {
                        Layout.preferredWidth: timeWidth.advanceWidth
                        text: entry.time
                        font: Theme.fontMonoCaption
                        color: Theme.textSecondary
                    }
                    Label {
                        Layout.preferredWidth: cueLog.width * 0.2
                        text: entry.input
                        font: Theme.fontCaption
                        color: Theme.textSecondary
                        elide: Text.ElideRight
                    }
                    Label {
                        Layout.preferredWidth: cueLog.width * 0.35
                        text: entry.message
                        font: Theme.fontCaption
                        color: Theme.textPrimary
                        elide: Text.ElideRight
                    }
                    Label {
                        objectName: "midiCueResult"
                        Layout.fillWidth: true
                        text: entry.result
                        font: Theme.fontCaption
                        // Cues that ran show in plain text. A cue with nothing to do stands out, since no one saw it fail.
                        color: entry.outcome === MidiCueLog.NothingToDo ? Theme.warning
                             : entry.outcome === MidiCueLog.Ran ? Theme.textPrimary : Theme.textTertiary
                        elide: Text.ElideRight
                    }
                }

                MenuTarget {
                    anchors.fill: parent
                    key: "cue:" + entry.serial
                    menuFor: () => {
                        // The text now, because a new cue moves the rows down.
                        cueMenu.copied = MidiCueLog.rowText(entry.index)
                        return cueMenu
                    }
                }
            }
        }
    }
}
