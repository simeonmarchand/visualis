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

    // Learn mode (#382) ends when the pane closes, so a cue sent later can't change a row the
    // operator can't see.
    // Learn mode doesn't end when Settings loses focus. The operator may switch to Ableton on this
    // Mac to send the cue.
    readonly property bool onScreen: visible && (Window.window?.visible ?? false)
    onOnScreenChanged: if (!onScreen) InputMappings.cancelLearn()
    Shortcut {
        sequence: "Escape"
        enabled: InputMappings.learningRow >= 0
        onActivated: InputMappings.cancelLearn()
    }

    BackgroundPicker {
        id: backgroundPicker
        objectName: "mappingBackgroundPicker"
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
    StartOverDialog {
        id: startOverDialog
        replacement: "all mapping profiles, not only the one in use, with one profile that has the default keys"
        onAccepted: InputMappings.startOver()
    }

    // The operator opened these for a profile or a row shown before: another library's, or the default
    // profile that stood in until the library could be read.
    Connections {
        target: InputMappings
        function onModelReset() {
            renameDialog.close()
            deleteDialog.close()
            backgroundPicker.close()
            startOverDialog.close()
            rowMenu.dismiss()
            profileMenu.dismiss()
        }
        // The menu identifies its row by position, which can change now.
        function onRowsInserted() { rowMenu.dismiss() }
        function onRowsRemoved() { rowMenu.dismiss() }
    }

    function toggleLearn(row: int) {
        if (InputMappings.learningRow === row)
            InputMappings.cancelLearn()
        else
            InputMappings.learn(row)
    }
    // `added` is the new row, or -1 if it was refused.
    function showAdded(added: int) {
        if (added >= 0)
            list.positionViewAtEnd()
    }

    VMenu {
        id: rowMenu
        objectName: "mappingMenu"
        property int row: -1
        property bool isMidi: false

        VMenuItem {
            objectName: "learnMappingItem"
            text: InputMappings.learningRow === rowMenu.row ? "Stop Learning" : "Learn"
            offered: rowMenu.isMidi
            onTriggered: pane.toggleLearn(rowMenu.row)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "removeMappingItem"
            text: "Remove"
            shortcutText: DeleteKey.picked === "mapping:" + rowMenu.row ? "\u232B" : ""
            onTriggered: InputMappings.removeRow(rowMenu.row)
        }
    }
    VMenu {
        id: spaceMenu
        objectName: "mappingSpaceMenu"
        VMenuItem {
            objectName: "addKeyMappingItem"
            text: "Add Key"
            onTriggered: pane.showAdded(InputMappings.addKeyRow())
        }
        VMenuItem {
            objectName: "addMidiMappingItem"
            text: "Add MIDI"
            onTriggered: pane.showAdded(InputMappings.addMidiRow())
        }
    }
    VMenu {
        id: profileMenu
        objectName: "mappingProfileMenu"
        VMenuItem {
            objectName: "newMappingProfileItem"
            text: "New Profile"
            onTriggered: InputMappings.addProfile()
        }
        VMenuItem {
            objectName: "duplicateMappingProfileItem"
            text: "Duplicate"
            onTriggered: InputMappings.duplicateProfile(InputMappings.activeIndex)
        }
        VMenuItem {
            objectName: "renameMappingProfileItem"
            text: "Rename…"
            onTriggered: renameDialog.open()
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "deleteMappingProfileItem"
            text: "Delete…"
            enabled: InputMappings.profileNames.length > 1
            onTriggered: deleteDialog.open()
        }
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
            MenuTarget {
                anchors.fill: parent
                key: "mappingProfile"
                menuFor: () => profileMenu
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

    // The keys below are then the defaults, and edits are refused (#610).
    ReadProblemCallout {
        objectName: "mappingReadProblem"
        visible: InputMappings.readProblem !== ""
        damaged: InputMappings.damaged
        message: "Your saved mappings couldn't be read: " + InputMappings.readProblem
              + ". These are the default keys, not yours. They work, but can't be changed until yours can be read. Nothing was saved over yours."
        onStartOver: startOverDialog.open()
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

        // A picked row is identified by its place, so the pick is cleared when places can change.
        Connections {
            target: InputMappings
            function onRowsInserted() { DeleteKey.forget("mapping") }
            function onRowsRemoved() { DeleteKey.forget("mapping") }
            function onModelReset() { DeleteKey.forget("mapping") }
        }

        // This is behind the rows, so it covers only the empty space.
        MenuTarget {
            parent: list
            anchors.fill: parent
            z: -1
            key: "space:mappings"
            menuFor: () => spaceMenu
        }

        delegate: Item {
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
            required property string slideText
            readonly property bool isMidi: source !== "key"
            readonly property string argumentKind: InputMappings.commands[pane.commandIndex(command)]?.argument ?? ""
            width: ListView.view.width - Theme.md
            height: controls.implicitHeight + Theme.xs * 2

            // The model fits the rest of the row to the edit or refuses the edit, so a control may
            // not show what the operator picked. Each combo binds again to what the model has.
            function set(fields: var) {
                InputMappings.setRow(index, fields)
            }

            // A click on the row outside its controls, or on its key, selects it for the Delete key
            // (#557). Delete then does what the row's trash button does. This also works while the
            // key button waits for a key, because Delete can't be mapped.
            VListRowBackground {
                anchors.fill: parent
                selected: deleteTarget.picked
            }
            DeleteTarget {
                id: deleteTarget
                anchors.fill: parent
                key: "mapping:" + row.index
                onRequested: InputMappings.removeRow(row.index)
            }
            MouseArea {
                objectName: "mappingRow" + row.index
                anchors.fill: parent
                onClicked: {
                    forceActiveFocus()   // out of a field, which would take the key
                    DeleteKey.pick(deleteTarget)
                }
            }

            ColumnLayout {
                id: controls
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm
                spacing: Theme.xs

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm

                    // A key row. Click it, then press the key. A second click cancels.
                    KeyCaptureButton {
                        objectName: "mappingKey" + row.index
                        visible: !row.isMidi
                        Layout.preferredWidth: 150
                        key: row.key
                        onClicked: DeleteKey.pick(deleteTarget)
                        onCaptured: key => {
                            DeleteKey.forget("mapping")   // Backspace may be meant for the key just set
                            row.set({ key: key })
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
                    // Fills in the message, channel and number from the next cue. A second click stops learn mode.
                    VButton {
                        objectName: "mappingLearn" + row.index
                        visible: row.isMidi
                        readonly property bool learning: InputMappings.learningRow === row.index
                        text: learning ? "Listening…" : "Learn"
                        variant: learning ? "primary" : "secondary"
                        onClicked: pane.toggleLearn(row.index)
                    }

                    VIcon {
                        name: "chevron-right"
                        size: 14
                        color: Theme.textTertiary
                    }
                    VComboBox {
                        objectName: "mappingCommand" + row.index
                        // Leaves out the commands whose argument Settings can't set, such as Go to Song
                        // Slide (#532). A row that already has one still offers it.
                        readonly property var choices: InputMappings.commands.filter(
                            c => c.settable || c.argument === row.argumentKind)
                        function shown(): int { return choices.findIndex(c => c.name === row.command) }
                        Layout.fillWidth: true
                        model: choices
                        textRole: "title"
                        currentIndex: shown()
                        onActivated: index => {
                            row.set({ command: choices[index].name })
                            currentIndex = Qt.binding(() => shown())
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
                    CommandArgumentField {
                        Layout.fillWidth: isSavedItem || kind === "background"
                        visible: row.pass === "" && row.argumentKind !== "song_slide"
                        kind: row.argumentKind
                        argument: row.argument
                        namePrefix: "mapping"
                        index: row.index
                        picker: backgroundPicker
                        onEdited: argument => row.set({ argument: argument })
                    }
                    // The slide's menu in Show sets a slide's hot key (#532), so this pane only names the slide.
                    Label {
                        objectName: "mappingSlide" + row.index
                        visible: row.argumentKind === "song_slide"
                        Layout.fillWidth: true
                        text: row.slideText
                        font: Theme.fontBody
                        color: Theme.textSecondary
                        elide: Text.ElideRight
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

            MenuTarget {
                anchors.fill: parent
                key: deleteTarget.key
                menuFor: () => {
                    rowMenu.row = row.index
                    rowMenu.isMidi = row.isMidi
                    return rowMenu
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
            onClicked: pane.showAdded(InputMappings.addKeyRow())
        }
        VButton {
            objectName: "addMidiMapping"
            text: "Add MIDI"
            iconName: "plus"
            onClicked: pane.showAdded(InputMappings.addMidiRow())
        }
        // A refused edit's reason replaces the learn hint, so the reason always shows.
        Label {
            objectName: "mappingReport"
            Layout.fillWidth: true
            text: InputMappings.report
                  || (InputMappings.learningRow >= 0 ? "Send the cue from Playback or Ableton now. Esc stops." : "")
            font: Theme.fontCaption
            color: InputMappings.report !== "" ? Theme.danger : Theme.textSecondary
            wrapMode: Text.WordWrap
        }
    }
}
