pragma ComponentBehavior: Bound
import QtQml
import QtQuick
import Visualis.Ui

// The windows that show the outputs on the operator screen (#424), one for each output. All are closed at
// launch.
Instantiator {
    id: root
    required property Window operatorWindow

    // The one with focus, or null.
    readonly property OutputInWindow front: {
        for (let i = 0; i < count; ++i) {
            const window = objectAt(i) as OutputInWindow
            if (window?.active)
                return window
        }
        return null
    }

    // Opens the window for the output `role`, or brings it to the front.
    function open(role: string) {
        for (let i = 0; i < count; ++i) {
            const window = objectAt(i) as OutputInWindow
            if (window.role === role)
                window.open()
        }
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
