pragma ComponentBehavior: Bound

import QtQuick
import Visualis.Ui

// Picks the display for one output. The Displays page of Settings and the first-run setup (#353)
// use it. `output` is the output's entry in OutputController.roles. The livestream doesn't take a
// free display on its own. It's used only once the operator gives it one, so its menu offers None.
VComboBox {
    id: choice

    required property var output
    readonly property bool optional: !output.takesFreeDisplay

    objectName: output.role + "DisplayChoice"
    focusPolicy: Qt.NoFocus
    model: optional ? [{ ref: "", label: "None" }].concat(OutputController.displays) : OutputController.displays
    textRole: "label"
    valueRole: "ref"
    currentIndex: assignedIndex()
    displayText: currentIndex < 0 ? "Choose a display" : currentText

    function assignedIndex(): int {
        if (count === 0)
            return -1
        const role = output.role
        if (optional && !OutputController.chosen.includes(role))
            return 0
        // "" means the chosen display is missing or the output is on a stand-in.
        // It doesn't mean None.
        const ref = OutputController.assignments[role] ?? ""
        return ref === "" ? -1 : indexOfValue(ref)
    }

    onActivated: {
        if (currentValue === "")
            OutputController.unassign(output.role)
        else
            OutputController.assign(output.role, currentValue)
        // Picking breaks the binding. Restore it so that the other role's picker
        // and replugs keep this one showing the real assignment.
        currentIndex = Qt.binding(choice.assignedIndex)
    }
}
