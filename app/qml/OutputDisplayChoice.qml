pragma ComponentBehavior: Bound

import QtQuick
import Visualis.Ui

// Picks the display for one output. The Displays page of Settings and the first-run setup (#353)
// use it. `output` is the output's entry in OutputController.roles.
VComboBox {
    id: choice

    required property var output

    objectName: output.role + "DisplayChoice"
    focusPolicy: Qt.NoFocus
    model: OutputController.displayChoices[output.role]
    textRole: "name"
    valueRole: "id"
    currentIndex: chosenIndex()
    displayText: currentIndex < 0 ? "Choose a display" : currentText

    function chosenIndex(): int {
        const id = OutputController.displayChoice[output.role]
        return count === 0 || id === undefined ? -1 : indexOfValue(id)
    }

    onActivated: {
        OutputController.chooseDisplay(output.role, currentValue)
        // Picking breaks the binding. Restore it so that the other role's picker
        // and replugs keep this one showing the real assignment.
        currentIndex = Qt.binding(choice.chosenIndex)
    }
}
