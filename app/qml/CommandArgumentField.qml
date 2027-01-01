import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The field for a command's argument, in Settings > Mappings and in the macro dialog (#428). It takes a slide or item
// number, a group's hot key, a saved item from its list, or a background. A song slide has no field, because only the
// slide's own menu sets it.
RowLayout {
    id: root
    spacing: Theme.sm

    // The command's `argument` in InputMappings.commands, such as "slide" or "prop".
    required property string kind
    required property var argument
    // The suffix of the object names, such as the 3 in "mappingArgument3".
    required property string namePrefix
    required property int index
    // The picker that opens for a background. Every row uses the same one.
    required property BackgroundPicker picker

    signal edited(argument: var)
    // What was typed can't be used, as VStepper's typedTextChanged tells the operator.
    signal typedTextChanged(problem: string)

    readonly property bool isNumber: kind === "slide" || kind === "item"
    readonly property bool isSavedItem: CommandItems.isSavedItem(kind)
    readonly property string argumentText: typeof argument === "string" ? argument : ""

    // The field counts from 1, because the operator numbers slides and items from 1.
    VStepper {
        objectName: root.namePrefix + "Argument" + root.index
        visible: root.isNumber
        Layout.preferredWidth: 90
        from: 1
        to: 999
        value: (typeof root.argument === "number" ? root.argument : 0) + 1
        onValueEdited: value => root.edited(value - 1)
        onTypedTextChanged: problem => root.typedTextChanged(problem)
    }
    TextField {
        objectName: root.namePrefix + "GroupKey" + root.index
        visible: root.kind === "group"
        Layout.preferredWidth: 56
        horizontalAlignment: Text.AlignHCenter
        Accessible.name: "Group's hot key"
        text: root.argumentText
        maximumLength: 1
        validator: RegularExpressionValidator {
            regularExpression: /[A-Za-z]/
        }
        onEditingFinished: {
            if (text.toUpperCase() !== root.argument)
                root.edited(text.toUpperCase())
            text = Qt.binding(() => root.argumentText)
        }
        // editingFinished isn't sent for an empty field, so it shows the key it still has.
        FieldFocus.onActiveChanged: {
            if (FieldFocus.active || acceptableInput)
                return
            text = Qt.binding(() => root.argumentText)
            root.typedTextChanged("A group's hot key was left empty.")
        }
    }
    VComboBox {
        id: itemChoice
        objectName: root.namePrefix + "Item" + root.index
        // Reading `revision` updates the list after an item is renamed, added or deleted.
        readonly property var choices: root.isSavedItem && CommandItems.revision >= 0 ? CommandItems.items(root.kind) : []
        function shown(): int { return choices.findIndex(c => c.id === root.argumentText) }
        visible: root.isSavedItem
        Layout.fillWidth: true
        Accessible.name: "Which one"
        model: choices
        textRole: "name"
        currentIndex: shown()
        displayText: currentIndex >= 0 ? currentText
                   : choices.length === 0 && root.argumentText === "" ? CommandItems.noneSaved(root.kind)
                   : root.argumentText === "" ? "Choose…" : root.capitalized(root.problem)
        onActivated: index => {
            root.edited(choices[index].id)
            currentIndex = Qt.binding(() => shown())
        }
    }
    VButton {
        objectName: root.namePrefix + "Background" + root.index
        visible: root.kind === "background"
        Layout.fillWidth: true
        Layout.preferredHeight: itemChoice.implicitHeight
        variant: "secondary"
        text: root.problem !== "" ? root.capitalized(root.problem) : root.backgroundName
        Accessible.name: "Background: " + text
        onClicked: root.picker.pick(root.argumentText, id => {
            if (id !== "")   // None is Clear Background
                root.edited(id)
        })
    }

    // A narrow field stays at the left.
    Item {
        visible: root.isNumber || root.kind === "group"
        Layout.fillWidth: true
    }

    // The reason the item can't be used, such as "a prop that's no longer in the library".
    readonly property string problem: CommandItems.revision >= 0 && argumentText !== "" && (isSavedItem || kind === "background")
                                      ? CommandItems.itemProblem(kind, argumentText) : ""
    readonly property string backgroundName: CommandItems.revision >= 0 && kind === "background"
                                             ? CommandItems.itemName(kind, argumentText) || "Choose…" : ""

    function capitalized(text: string): string {
        return text.charAt(0).toUpperCase() + text.slice(1)
    }
}
