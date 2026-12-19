pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The Mappings pane in Settings (#381), modeled on ProPresenter's Key Mappings and MIDI Map. A
// profile maps keys and MIDI messages to operator commands. The library keeps every profile, and
// this computer uses the one picked at the top, as it uses the MIDI inputs ticked in the MIDI tab.
ColumnLayout {
    id: pane
    objectName: "mappingsPane"
    spacing: Theme.md

    readonly property var sourceChoices: [
        { value: "note_on", text: "Note On" },
        { value: "program_change", text: "Program Change" },
        { value: "control_change", text: "Control Change" },
    ]
    readonly property var channelChoices: ["Any channel"].concat(Array.from({ length: 16 }, (_, i) => "Channel " + (i + 1)))

    function commandIndex(name: string): int {
        return InputMappings.commands.findIndex(c => c.name === name)
    }

    // Learn mode (#382) ends when the pane goes, so a cue sent later can't change a row unseen.
    // Not when Settings loses focus: the operator may switch to Ableton on this Mac to send the cue.
    onVisibleChanged: if (!visible) InputMappings.cancelLearn()
    Connections {
        target: pane.Window.window
        function onVisibleChanged() {
            if (!pane.Window.window.visible)
                InputMappings.cancelLearn()
        }
    }
    Shortcut {
        sequence: "Escape"
        enabled: InputMappings.learningRow >= 0
        onActivated: InputMappings.cancelLearn()
    }

    NameDialog {
        id: renameDialog
        objectName: "renameProfileDialog"
        title: "Rename profile"
        placeholder: "Profile name, e.g. Rehearsal"
        initialName: InputMappings.profileNames[InputMappings.activeIndex] ?? ""
        onChosen: name => InputMappings.renameProfile(InputMappings.activeIndex, name)
    }
    DeleteConfirm {
        id: deleteDialog
        objectName: "deleteProfileDialog"
        title: "Delete this profile?"
        message: "\"" + (InputMappings.profileNames[InputMappings.activeIndex] ?? "") + "\" and its mappings will be deleted for every computer that uses this library."
        onAccepted: InputMappings.removeProfile(InputMappings.activeIndex)
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.sm

        Label {
            text: "Profile"
            font: Theme.fontBody
            color: Theme.textSecondary
        }
        VComboBox {
            objectName: "mappingProfileChoice"
            Layout.fillWidth: true
            model: InputMappings.profileNames
            currentIndex: InputMappings.activeIndex
            onActivated: index => {
                InputMappings.activeIndex = index
                currentIndex = Qt.binding(() => InputMappings.activeIndex)
            }
        }
        VIconButton {
            objectName: "addMappingProfile"
            iconName: "plus"
            tooltipText: "New profile with the default keys"
            onClicked: InputMappings.addProfile()
        }
        VIconButton {
            objectName: "duplicateMappingProfile"
            iconName: "copy"
            tooltipText: "Duplicate this profile"
            onClicked: InputMappings.duplicateProfile(InputMappings.activeIndex)
        }
        VIconButton {
            objectName: "renameMappingProfile"
            iconName: "edit"
            tooltipText: "Rename this profile"
            onClicked: renameDialog.open()
        }
        VIconButton {
            objectName: "deleteMappingProfile"
            iconName: "trash"
            tooltipText: "Delete this profile"
            enabled: InputMappings.profileNames.length > 1
            onClicked: deleteDialog.open()
        }
    }

    Label {
        Layout.fillWidth: true
        text: "This computer uses the profile picked here. Keys work in Show while the operator window is in front. MIDI comes from the inputs ticked in the MIDI tab."
        font: Theme.fontCaption
        color: Theme.textTertiary
        wrapMode: Text.WordWrap
    }

    ListView {
        id: list
        objectName: "mappingListView"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        model: InputMappings
        spacing: Theme.sm
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: VScrollBar {}

        delegate: ColumnLayout {
            id: row
            required property int index
            required property string source
            required property string key
            required property int channel
            required property int number
            required property string pass
            required property int countFrom
            required property string command
            required property var argument
            required property bool anyNumber
            required property list<string> passes
            readonly property bool isMidi: source !== "key"
            readonly property string argumentKind: InputMappings.commands[pane.commandIndex(command)]?.argument ?? ""
            width: ListView.view.width - Theme.md
            spacing: Theme.xs

            // The model fits the rest of the row to the edit or refuses the edit, so a control may
            // not show what the operator picked. Each combo binds again to what the model has.
            function set(fields: var) {
                InputMappings.setRow(index, fields)
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.sm

                // A key row. Click it, then press the key. A second click cancels.
                VButton {
                    id: keyCapture
                    objectName: "mappingKey" + row.index
                    visible: !row.isMidi
                    property bool capturing: false
                    Layout.preferredWidth: 150
                    text: capturing ? "Press a key…" : row.key !== "" ? row.key : "No key"
                    onClicked: {
                        capturing = !capturing
                        if (capturing)
                            forceActiveFocus()
                    }
                    onActiveFocusChanged: if (!activeFocus) capturing = false
                    Keys.onPressed: event => {
                        if (!capturing) {
                            event.accepted = false   // Tab and Space work as on any button
                            return
                        }
                        const text = InputMappings.keyText(event.key, event.modifiers)
                        if (text === "")
                            return   // a modifier on its own: wait for the key
                        event.accepted = true
                        capturing = false
                        row.set({ key: text })
                    }
                }

                // A MIDI row has the message, its channel, and its number.
                VComboBox {
                    objectName: "mappingSource" + row.index
                    visible: row.isMidi
                    Layout.preferredWidth: 150
                    model: pane.sourceChoices
                    textRole: "text"
                    function shown(): int { return pane.sourceChoices.findIndex(c => c.value === row.source) }
                    currentIndex: shown()
                    onActivated: index => {
                        row.set({ source: pane.sourceChoices[index].value })
                        currentIndex = Qt.binding(() => shown())
                    }
                }
                VComboBox {
                    objectName: "mappingChannel" + row.index
                    visible: row.isMidi
                    Layout.preferredWidth: 120
                    model: pane.channelChoices
                    currentIndex: row.channel
                    onActivated: index => {
                        row.set({ channel: index })
                        currentIndex = Qt.binding(() => row.channel)
                    }
                }
                VStepper {
                    objectName: "mappingNumber" + row.index
                    visible: row.isMidi && !row.anyNumber
                    Layout.preferredWidth: 90
                    from: 0
                    to: 127
                    value: row.number
                    onValueEdited: value => row.set({ number: value })
                }
                Label {
                    visible: row.anyNumber
                    text: row.source === "note_on" ? "Any note" : "Any program"
                    font: Theme.fontBody
                    color: Theme.textSecondary
                }
                // Fills in the message, channel and number from the next cue; a second click stops.
                VButton {
                    objectName: "mappingLearn" + row.index
                    visible: row.isMidi
                    readonly property bool learning: InputMappings.learningRow === row.index
                    text: learning ? "Listening…" : "Learn"
                    variant: learning ? "primary" : "secondary"
                    onClicked: learning ? InputMappings.cancelLearn() : InputMappings.learn(row.index)
                }

                VIcon {
                    name: "chevron-right"
                    size: 14
                    color: Theme.textTertiary
                }
                VComboBox {
                    objectName: "mappingCommand" + row.index
                    Layout.fillWidth: true
                    model: InputMappings.commands
                    textRole: "title"
                    currentIndex: pane.commandIndex(row.command)
                    onActivated: index => {
                        row.set({ command: InputMappings.commands[index].name })
                        currentIndex = Qt.binding(() => pane.commandIndex(row.command))
                    }
                }
                VIconButton {
                    objectName: "mappingRemove" + row.index
                    iconName: "trash"
                    tooltipText: "Remove this mapping"
                    onClicked: InputMappings.removeRow(row.index)
                }
            }

            // The command's argument is a set slide, item or group, or for MIDI the number in the
            // message.
            RowLayout {
                visible: row.argumentKind !== ""
                Layout.fillWidth: true
                Layout.leftMargin: 150 + Theme.sm
                spacing: Theme.sm

                VComboBox {
                    id: passChoice
                    objectName: "mappingPass" + row.index
                    // The passes the row can use come from the model; this only names them.
                    readonly property var choices: {
                        const what = row.argumentKind === "slide" ? "slide" : "item"
                        const from = row.source === "control_change" ? "the value" : row.source === "note_on" ? "the note" : "the program"
                        const labels = {
                            "": "Set " + what,
                            "number": "The " + what + " is " + from,
                            "item_and_slide": "The note is the item, the velocity the slide",
                        }
                        return row.passes.map(p => ({ value: p, text: labels[p] }))
                    }
                    function shown(): int { return Math.max(0, choices.findIndex(c => c.value === row.pass)) }
                    visible: row.passes.length > 1
                    Layout.preferredWidth: 290
                    model: choices
                    textRole: "text"
                    currentIndex: shown()
                    onActivated: index => {
                        row.set({ pass: choices[index].value })
                        currentIndex = Qt.binding(() => shown())
                    }
                }
                // Shown counting from 1, as the operator numbers slides and items.
                VStepper {
                    objectName: "mappingArgument" + row.index
                    visible: row.pass === "" && row.argumentKind !== "group"
                    Layout.preferredWidth: 90
                    from: 1
                    to: 999
                    value: (typeof row.argument === "number" ? row.argument : 0) + 1
                    onValueEdited: value => row.set({ argument: value - 1 })
                }
                TextField {
                    objectName: "mappingGroupKey" + row.index
                    visible: row.argumentKind === "group"
                    Layout.preferredWidth: 56
                    horizontalAlignment: Text.AlignHCenter
                    text: typeof row.argument === "string" ? row.argument : ""
                    maximumLength: 1
                    validator: RegularExpressionValidator {
                        regularExpression: /[A-Za-z]/
                    }
                    onEditingFinished: {
                        if (text.toUpperCase() !== row.argument)
                            row.set({ argument: text.toUpperCase() })
                        text = Qt.binding(() => typeof row.argument === "string" ? row.argument : "")
                    }
                }
                VComboBox {
                    objectName: "mappingCountFrom" + row.index
                    visible: row.pass !== ""
                    Layout.preferredWidth: 150
                    // With item and slide this counts only the item: velocity 1 is the first slide.
                    model: row.pass === "item_and_slide" ? ["Note 0 is item 1", "Note 1 is item 1"]
                                                         : ["0 is the first", "1 is the first"]
                    currentIndex: row.countFrom
                    onActivated: index => {
                        row.set({ countFrom: index })
                        currentIndex = Qt.binding(() => row.countFrom)
                    }
                }
                Item {
                    Layout.fillWidth: true
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.md

        VButton {
            objectName: "addKeyMapping"
            text: "Add Key"
            iconName: "plus"
            onClicked: {
                if (InputMappings.addKeyRow() >= 0)
                    list.positionViewAtEnd()
            }
        }
        VButton {
            objectName: "addMidiMapping"
            text: "Add MIDI"
            iconName: "plus"
            onClicked: {
                if (InputMappings.addMidiRow() >= 0)
                    list.positionViewAtEnd()
            }
        }
        Label {
            objectName: "mappingLearnHint"
            visible: InputMappings.learningRow >= 0
            Layout.fillWidth: true
            text: "Send the cue from Playback or Ableton now. Esc stops."
            font: Theme.fontCaption
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
        Label {
            objectName: "mappingReport"
            visible: InputMappings.learningRow < 0
            Layout.fillWidth: true
            text: InputMappings.report
            font: Theme.fontCaption
            color: Theme.danger
            wrapMode: Text.WordWrap
        }
    }
}
