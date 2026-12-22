import QtQuick
import Visualis.Ui

// Delete, or Backspace, which is the Mac's delete key, deletes the last thing clicked in `target` if
// it can be deleted (#557). DeleteKey decides what that thing is. Unlike the live keys, this key works
// only while `target` is active. It does nothing while the operator types or a dialog or menu is open.
Shortcut {
    required property Window target
    readonly property bool editingText: target.activeFocusItem instanceof TextInput
                                        || target.activeFocusItem instanceof TextEdit

    sequences: ["Del", "Backspace"]
    context: Qt.WindowShortcut
    autoRepeat: false
    enabled: DeleteKey.window === target && !editingText && OpenDialogs.count === 0
    onActivated: DeleteKey.press()
}
