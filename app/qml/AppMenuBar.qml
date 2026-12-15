pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The menu bar (#260): the native one at the top of the screen on macOS, where Qt moves About,
// Settings… and Quit into the app menu by their text; drawn in the window elsewhere.
MenuBar {
    id: bar

    required property Window operatorWindow
    required property SettingsWindow settingsWindow

    // Whether File > Import can start now; Main turns it off while a dialog is up or the
    // library couldn't open.
    property bool importEnabled: true

    signal aboutRequested()
    signal importFromPlanningCenterRequested()
    signal importPowerPointRequested()

    // The window with focus that has menus to act on: the operator window or Settings, not an output.
    readonly property Window frontWindow: operatorWindow.active ? operatorWindow
                                          : settingsWindow.active ? settingsWindow : null
    // The text field with focus in that window, for the Edit menu; else null. A TextInput or a
    // TextEdit, which share no type with these methods.
    readonly property var focusedText: {
        const f = frontWindow ? frontWindow.activeFocusItem : null
        return f instanceof TextInput || f instanceof TextEdit ? f : null
    }

    Menu {
        title: "&File"
        // Importing a plan is a weekly action, so it's here, not in Settings (#262).
        Action {
            objectName: "importFromPlanningCenterAction"
            text: "Import from Planning Center…"
            enabled: bar.importEnabled
            onTriggered: bar.importFromPlanningCenterRequested()
        }
        Action {
            objectName: "importPowerPointAction"
            text: "Import PowerPoint…"
            enabled: bar.importEnabled
            onTriggered: bar.importPowerPointRequested()
        }
        MenuSeparator {}
        // Opens the Backup tab of Settings. It shows the backup's outcome, or the place to choose a
        // folder when none is chosen yet (#350).
        Action {
            objectName: "backUpLibraryAction"
            text: "Back Up Library Now"
            enabled: !LibraryBackup.running
            onTriggered: {
                LibraryBackup.backUpNow()
                bar.settingsWindow.bringToFront("Backup")
            }
        }
        MenuSeparator {}
        Action {
            objectName: "settingsAction"
            text: "Settings…"
            shortcut: StandardKey.Preferences
            onTriggered: bar.settingsWindow.bringToFront("")
        }
        // No separator here: on macOS Settings… moves to the app menu, which would leave two in a row.
        // Only Settings closes this way: closing the operator window quits the app.
        Action {
            objectName: "closeWindowAction"
            text: "Close Window"
            shortcut: StandardKey.Close
            enabled: bar.settingsWindow.active
            onTriggered: bar.settingsWindow.close()
        }
        Action {
            text: "Quit Visualis"
            shortcut: StandardKey.Quit
            onTriggered: bar.operatorWindow.close()   // through its onClosing, so typing is saved
        }
    }
    Menu {
        title: "&Edit"
        Action { text: "Undo"; shortcut: StandardKey.Undo; enabled: bar.focusedText?.canUndo ?? false; onTriggered: bar.focusedText.undo() }
        Action { text: "Redo"; shortcut: StandardKey.Redo; enabled: bar.focusedText?.canRedo ?? false; onTriggered: bar.focusedText.redo() }
        MenuSeparator {}
        Action { text: "Cut"; shortcut: StandardKey.Cut; enabled: bar.focusedText !== null; onTriggered: bar.focusedText.cut() }
        Action { text: "Copy"; shortcut: StandardKey.Copy; enabled: bar.focusedText !== null; onTriggered: bar.focusedText.copy() }
        Action { text: "Paste"; shortcut: StandardKey.Paste; enabled: bar.focusedText?.canPaste ?? false; onTriggered: bar.focusedText.paste() }
        Action { text: "Select All"; shortcut: StandardKey.SelectAll; enabled: bar.focusedText !== null; onTriggered: bar.focusedText.selectAll() }
    }
    Menu {
        title: "&Window"
        Action { text: "Minimize"; shortcut: "Ctrl+M"; enabled: bar.frontWindow !== null; onTriggered: bar.frontWindow.showMinimized() }
        Action {
            text: "Zoom"
            enabled: bar.frontWindow !== null
            onTriggered: {
                if (bar.frontWindow.visibility === Window.Maximized)
                    bar.frontWindow.showNormal()
                else
                    bar.frontWindow.showMaximized()
            }
        }
    }
    Menu {
        title: "&Help"
        Action {
            text: "About Visualis"
            onTriggered: bar.aboutRequested()
        }
    }
}
