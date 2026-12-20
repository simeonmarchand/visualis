pragma ComponentBehavior: Bound

import QtQuick
import Visualis.Ui

// Picks the display for one output: Settings > Displays and the first-run setup (#353) use it.
// `output` is the output's entry in OutputController.roles. The livestream takes no free display,
// so it is used only once the operator gives it a display, and its menu offers None for that reason.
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
        // Picking breaks the binding; restore it so the other role's picker
        // and replugs keep this one showing the real assignment.
        currentIndex = Qt.binding(choice.assignedIndex)
    }
}
