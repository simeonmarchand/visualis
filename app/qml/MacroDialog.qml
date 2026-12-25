pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Adds a macro (#428), or edits the one whose id is passed to openFor(). It doesn't run the macro. If a save fails, the
// dialog stays open and shows the reason.
VDialog {
    id: dialog
    objectName: "macroDialog"
    title: macroId === "" ? "New Macro" : "Edit Macro"
    iconName: "layers"
    preferredWidth: 640

    property string macroId: ""
    // The steps, in the form that Macros.steps uses. Each edit replaces the whole array, so bindings on it update.
    property var steps: []
    property string typedProblem: ""
    readonly property var choices: InputMappings.commands.filter(c => c.step)
    readonly property string problem: Macros.problem(nameField.text, steps)

    function openFor(id: string) {
        const saved = Macros.fields(id)
        macroId = id
        steps = saved.steps ?? []
        nameField.text = saved.name ?? ""
        typedProblem = ""
        Macros.clearReport()
        open()
        nameField.selectAll()
        nameField.forceActiveFocus()
    }

    function setStep(index: int, step: var) {
        steps = steps.map((s, i) => i === index ? step : s)
    }
    // Changing to a command of the same kind, such as Show Prop to Hide Prop, keeps the argument. A mapping row does
    // the same.
    function setCommand(index: int, command: var) {
        form.finishTyping()
        const before = choices.find(c => c.name === steps[index].command)
        const argument = before?.argument === command.argument ? steps[index].argument : CommandItems.first(command.argument)
        setStep(index, { command: command.name, argument: argument, known: true })
    }
    function moveStep(index: int, by: int) {
        form.finishTyping()
        const next = steps.slice()
        next.splice(index + by, 0, next.splice(index, 1)[0])
        steps = next
    }
    function removeStep(index: int) {
        form.finishTyping()
        steps = steps.filter((s, i) => i !== index)
    }
    function addStep() {
        form.finishTyping()
        steps = steps.concat([{ command: "", known: true }])
        Qt.callLater(() => stepList.positionViewAtEnd())
    }

    function save() {
        // If a typed number had to change, the operator sees what would be saved before it is.
        form.finishTyping()
        if (typedProblem !== "")
            return
        if (macroId === "" ? Macros.add(nameField.text, steps) : Macros.edit(macroId, nameField.text, steps))
            accept()
    }

    onRejected: Macros.clearReport()

    readonly property BackgroundPicker picker: BackgroundPicker {
        id: backgroundPicker
        objectName: "macroBackgroundPicker"
    }

    contentItem: ColumnLayout {
        id: form
        spacing: Theme.md

        // Takes a number or a key still being typed before a click on another control acts. On a Mac the click
        // leaves the focus in the field.
        function finishTyping() {
            dialog.typedProblem = ""
            if (stepList.activeFocus && Window.activeFocusItem instanceof TextInput)
                nameField.forceActiveFocus()
        }

        TextField {
            id: nameField
            objectName: "macroName"
            Layout.fillWidth: true
            placeholderText: "Name, such as Sermon Start"
            maximumLength: Macros.maxNameLength
            Accessible.name: "Name"
        }

        ListView {
            id: stepList
            objectName: "macroSteps"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: Math.min(contentHeight, 360)
            visible: count > 0
            clip: true
            spacing: Theme.xs
            boundsBehavior: Flickable.StopAtBounds
            // The model is the number of steps, not the steps, so a row keeps its fields and their focus during an edit.
            model: dialog.steps.length
            ScrollBar.vertical: VScrollBar {}

            delegate: RowLayout {
                id: row
                required property int index
                readonly property var step: dialog.steps[index] ?? { command: "", known: true }
                readonly property string kind: dialog.choices.find(c => c.name === step.command)?.argument ?? ""
                width: ListView.view.width - Theme.md
                spacing: Theme.xs

                Label {
                    Layout.preferredWidth: 20
                    text: row.index + 1
                    horizontalAlignment: Text.AlignRight
                    color: Theme.textTertiary
                    font: Theme.fontCaption
                }
                VComboBox {
                    objectName: "macroCommand" + row.index
                    function shown(): int { return dialog.choices.findIndex(c => c.name === row.step.command) }
                    Layout.fillWidth: row.kind === ""
                    Layout.preferredWidth: 210
                    visible: row.step.known
                    Accessible.name: "Step " + (row.index + 1)
                    model: dialog.choices
                    textRole: "title"
                    currentIndex: shown()
                    displayText: currentIndex >= 0 ? currentText : "Choose a command"
                    onActivated: index => {
                        dialog.setCommand(row.index, dialog.choices[index])
                        currentIndex = Qt.binding(() => shown())
                    }
                }
                // This version can't run this step. The macro keeps it, and the operator can move or remove it.
                Label {
                    objectName: "macroUnknown" + row.index
                    Layout.fillWidth: true
                    visible: !row.step.known
                    text: row.step.title ?? ""
                    color: Theme.warning
                    font: Theme.fontBody
                    elide: Text.ElideRight
                }
                CommandArgumentField {
                    Layout.fillWidth: true
                    visible: row.kind !== ""
                    kind: row.kind
                    argument: row.step.argument
                    namePrefix: "macro"
                    index: row.index
                    picker: backgroundPicker
                    onTypedTextChanged: problem => dialog.typedProblem = problem + " Check the step, then save."
                    onEdited: argument => dialog.setStep(row.index, Object.assign({}, row.step, { argument: argument }))
                }
                VIconButton {
                    objectName: "macroStepUp" + row.index
                    iconName: "arrow-up"
                    tooltipText: "Move up"
                    enabled: row.index > 0
                    onClicked: dialog.moveStep(row.index, -1)
                }
                VIconButton {
                    objectName: "macroStepDown" + row.index
                    iconName: "arrow-down"
                    tooltipText: "Move down"
                    enabled: row.index < dialog.steps.length - 1
                    onClicked: dialog.moveStep(row.index, 1)
                }
                VIconButton {
                    objectName: "macroStepRemove" + row.index
                    iconName: "trash"
                    tooltipText: "Remove this step"
                    onClicked: dialog.removeStep(row.index)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.md

            VButton {
                objectName: "macroAddStep"
                text: "Add Step"
                variant: "secondary"
                enabled: dialog.steps.length < Macros.maxSteps
                onClicked: dialog.addStep()
            }
            // Shows why Save is disabled, or why the last save failed.
            Label {
                objectName: "macroProblem"
                Layout.fillWidth: true
                readonly property string warning: dialog.typedProblem !== "" ? dialog.typedProblem : Macros.report
                text: warning !== "" ? warning : dialog.problem !== "" ? "To save, " + dialog.problem + "." : ""
                color: warning !== "" ? Theme.warning : Theme.textTertiary
                font: Theme.fontCaption
                wrapMode: Text.WordWrap
            }
        }
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            onClicked: dialog.reject()
        }

        Item { Layout.fillWidth: true }

        VButton {
            objectName: "macroSave"
            text: "Save"
            variant: "primary"
            enabled: dialog.problem === ""
            onClicked: dialog.save()
        }
    }
}
