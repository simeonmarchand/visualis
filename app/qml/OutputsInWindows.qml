pragma ComponentBehavior: Bound
import QtQml
import QtQuick
import Visualis.Ui

// The outputs in windows on the operator screen (#424), one window for each output. All of them are
// closed at launch.
Instantiator {
    id: root
    required property Window operatorWindow

    // The window that has focus, or null.
    readonly property OutputInWindow front: find(window => window.active)

    // Opens the window for the output `role`, or brings it to the front.
    function open(role: string) {
        const window = find(w => w.role === role)
        if (window)
            window.open()
        else
            console.warn(`OutputsInWindows: no output "${role}"`)
    }

    // The first window that `matches` accepts, or null.
    function find(matches: var): OutputInWindow {
        for (let i = 0; i < count; ++i) {
            const window = objectAt(i) as OutputInWindow
            if (window && matches(window))   // null while the windows are being made
                return window
        }
        return null
    }

    model: OutputController.roles
    delegate: OutputInWindow {
        required property var modelData
        required property int index
        role: modelData.role
        operatorWindow: root.operatorWindow
        cascade: index * 32
    }
}
