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
    // The output in a window (#424) that has focus, or null.
    property Window outputInWindow: null

    // Whether the File items that add to or read the library are enabled. Main disables them while a
    // dialog is open or if the library couldn't open.
    property bool libraryActionsEnabled: true
    // Those items work from Settings, but their keys don't (#558).
    readonly property bool _fileKeys: !settingsWindow.active

    // Whether the Live menu's keys work. Main turns them off when it turns off the mapped live keys, for
    // example while the operator types, because ⌘← and ⌘→ move the cursor in a text field. The menu items
    // still work.
    property bool liveKeysEnabled: false

    // What the Edit menu acts on while the operator isn't typing (#558).
    required property PickedSlide pickedSlide
    // Whether they act on Theme mode instead. Duplicate is then for the template, and Paste for a copied box (#642).
    property bool themeInFront: false
    property bool canPasteBox: false
    // The box that the user picked there, as in TemplateEditor.regions, or null. Cut, Copy and Duplicate act on it.
    property var pickedBox: null
    property bool canSelectAllSlides: false
    // Whether Theme mode has one of the library's own templates open, for File > Export Template…
    property bool canExportTemplate: false

    // Whether the mode shows something to print, either the open service or the song being edited.
    property bool canPrint: false

    signal aboutRequested()
    signal slideCommandRequested(string command)   // on pickedSlide: "cut", "copy", "paste" or "duplicate"
    signal boxCommandRequested(string command)   // the same, in Theme mode
    signal duplicateTemplateRequested()
    signal selectAllSlidesRequested()
    signal newServiceRequested()
    signal newSongRequested()
    signal importFromPlanningCenterRequested()
    signal importPowerPointRequested()
    signal exportLibraryRequested()
    signal exportTemplateRequested()
    signal importLibraryRequested()
    signal printRequested()
    signal songUsageReportRequested()

    // The focused window that the menus act on. It is the operator window, Settings or an output in a
    // window. It is never an output's own window.
    readonly property Window frontWindow: operatorWindow.active ? operatorWindow
                                          : settingsWindow.active ? settingsWindow : outputInWindow
    // The text field with focus in that window, for the Edit menu; else null. A TextInput or a
    // TextEdit, which share no type with these methods.
    readonly property var focusedText: {
        const f = frontWindow ? frontWindow.activeFocusItem : null
        return f instanceof TextInput || f instanceof TextEdit ? f : null
    }
    // The editor for the operator window's current mode, which has its own undo history (#404),
    // or null. It is a SongEditor or a TemplateEditor, and the two share no type. Main sets it.
    property var editHistory: null
    // Undo or Redo is for editHistory. Main asks first if the step changes what's on air (#594).
    signal undoRequested()
    signal redoRequested()
    readonly property var _history: frontWindow === operatorWindow ? editHistory : null
    // Undo and Redo act on the field being typed in while it has something to undo or redo, else
    // on that editor.
    readonly property bool _textUndoes: focusedText?.canUndo ?? false
    readonly property bool _textRedoes: focusedText?.canRedo ?? false

    readonly property bool _pastesBox: themeInFront && focusedText === null
    function _run(command: string) {
        if (bar.themeInFront)
            bar.boxCommandRequested(command)
        else
            bar.slideCommandRequested(command)
    }

    Menu {
        title: "&File"
        Action {
            objectName: "newServiceAction"
            text: "New Service…"
            shortcut: bar._fileKeys ? "Ctrl+N" : ""
            enabled: bar.libraryActionsEnabled
            onTriggered: bar.newServiceRequested()
        }
        Action {
            objectName: "newSongAction"
            text: "New Song…"
            shortcut: bar._fileKeys ? "Ctrl+Shift+N" : ""
            enabled: bar.libraryActionsEnabled
            onTriggered: bar.newSongRequested()
        }
        MenuSeparator {}
        // Importing a plan is a weekly action, so it's here, not in Settings (#262).
        Action {
            objectName: "importFromPlanningCenterAction"
            text: "Import from Planning Center…"
            shortcut: bar._fileKeys ? "Ctrl+Shift+I" : ""
            enabled: bar.libraryActionsEnabled
            onTriggered: bar.importFromPlanningCenterRequested()
        }
        Action {
            objectName: "importPowerPointAction"
            text: "Import PowerPoint…"
            shortcut: bar._fileKeys ? "Ctrl+I" : ""
            enabled: bar.libraryActionsEnabled
            onTriggered: bar.importPowerPointRequested()
        }
        MenuSeparator {}
        // Prints the open service, or the song in Edit and Reflow (#432). The service's and the song's own
        // menus have Print… too.
        Action {
            objectName: "printAction"
            text: "Print…"
            shortcut: bar._fileKeys ? "Ctrl+P" : ""
            enabled: bar.libraryActionsEnabled && bar.canPrint
            onTriggered: bar.printRequested()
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
        // A readable copy of everything, media included, for another library or Mac (#352).
        Action {
            objectName: "exportLibraryAction"
            text: "Export Library…"
            enabled: bar.libraryActionsEnabled && !LibraryExporter.running
            onTriggered: bar.exportLibraryRequested()
        }
        // Exports Theme mode's template and its background (#430). A service, song or presentation has
        // Export… in its own menu.
        Action {
            objectName: "exportTemplateAction"
            text: "Export Template…"
            enabled: bar.libraryActionsEnabled && bar.canExportTemplate && !LibraryExporter.running
            onTriggered: bar.exportTemplateRequested()
        }
        // Adds an export's items to this library and replaces nothing (#540). Restoring a backup
        // replaces the library.
        Action {
            objectName: "importLibraryAction"
            text: "Import Library…"
            enabled: bar.libraryActionsEnabled && !LibraryImporter.running
            onTriggered: bar.importLibraryRequested()
        }
        MenuSeparator {}
        // Lists the songs shown, for a church that reports them to CCLI (#378).
        Action {
            objectName: "songUsageReportAction"
            text: "Song Usage Report…"
            enabled: bar.libraryActionsEnabled
            onTriggered: bar.songUsageReportRequested()
        }
        MenuSeparator {}
        Action {
            objectName: "settingsAction"
            text: "Settings…"
            shortcut: StandardKey.Preferences
            onTriggered: bar.settingsWindow.bringToFront("")
        }
        // ProPresenter has this in the app menu, but Qt moves only Settings…, About and Quit there.
        // ProPresenter's Option+K would stop "˚" being typed in text fields, so it's Cmd+Option+K.
        Action {
            objectName: "keyMappingsAction"
            text: "Key Mappings…"
            shortcut: "Ctrl+Alt+K"
            onTriggered: bar.settingsWindow.bringToFront("Mappings")
        }
        // No separator here: on macOS Settings… moves to the app menu, which would leave two in a row.
        // Only Settings and an output in a window close this way, because closing the operator window quits
        // the app.
        Action {
            objectName: "closeWindowAction"
            text: "Close Window"
            shortcut: StandardKey.Close
            enabled: bar.frontWindow !== null && bar.frontWindow !== bar.operatorWindow
            onTriggered: bar.frontWindow.close()
        }
        Action {
            objectName: "quitAction"
            text: "Quit Visualis"
            shortcut: StandardKey.Quit
            onTriggered: bar.operatorWindow.close()   // through its onClosing, which may ask and saves the typing
        }
    }
    Menu {
        title: "&Edit"
        Action {
            objectName: "undoAction"
            text: "Undo"
            shortcut: StandardKey.Undo
            enabled: bar._textUndoes || (bar._history?.canUndo ?? false)
            onTriggered: bar._textUndoes ? bar.focusedText.undo() : bar.undoRequested()
        }
        Action {
            objectName: "redoAction"
            text: "Redo"
            shortcut: StandardKey.Redo
            enabled: bar._textRedoes || (bar._history?.canRedo ?? false)
            onTriggered: bar._textRedoes ? bar.focusedText.redo() : bar.redoRequested()
        }
        MenuSeparator {}
        // These four act on the text while the operator types, and otherwise on slides (#558) or on a template's box
        // (#642).
        Action {
            objectName: "cutAction"
            text: bar.pickedBox ? "Cut Box" : "Cut"
            shortcut: StandardKey.Cut
            enabled: bar.focusedText !== null || (bar.themeInFront ? bar.pickedBox?.removeRefusal === "" : bar.pickedSlide.canCut)
            onTriggered: bar.focusedText ? bar.focusedText.cut() : bar._run("cut")
        }
        Action {
            objectName: "copyAction"
            text: bar.pickedBox ? "Copy Box" : "Copy"
            shortcut: StandardKey.Copy
            enabled: bar.focusedText !== null || (bar.themeInFront ? bar.pickedBox !== null : bar.pickedSlide.canCopy)
            onTriggered: bar.focusedText ? bar.focusedText.copy() : bar._run("copy")
        }
        Action {
            objectName: "pasteAction"
            text: bar._pastesBox ? "Paste Box" : "Paste"
            shortcut: StandardKey.Paste
            enabled: bar.focusedText?.canPaste ?? (bar._pastesBox ? bar.canPasteBox : bar.pickedSlide.canPaste)
            onTriggered: bar.focusedText ? bar.focusedText.paste() : bar._run("paste")
        }
        Action {
            objectName: "duplicateAction"
            text: bar.pickedBox ? "Duplicate Box" : bar.themeInFront ? "Duplicate Template" : "Duplicate"
            shortcut: "Ctrl+D"
            enabled: bar.focusedText === null
                     && (bar.pickedBox ? bar.pickedBox.duplicateRefusal === ""
                                       : bar.pickedSlide.canDuplicate || bar.themeInFront)
            onTriggered: !bar.pickedBox && bar.themeInFront ? bar.duplicateTemplateRequested() : bar._run("duplicate")
        }
        Action {
            objectName: "selectAllAction"
            text: "Select All"
            shortcut: StandardKey.SelectAll
            enabled: bar.focusedText !== null || bar.canSelectAllSlides
            onTriggered: bar.focusedText ? bar.focusedText.selectAll() : bar.selectAllSlidesRequested()
        }
    }
    Menu {
        title: "&Live"
        // Steps through the media playlist that the background was started from (#423). ProPresenter uses
        // the same keys.
        Action {
            objectName: "nextBackgroundAction"
            text: "Next Background"
            shortcut: bar.liveKeysEnabled ? "Ctrl+Right" : ""
            enabled: BackgroundSequence.canStep
            onTriggered: Commands.run("next_background")
        }
        Action {
            objectName: "previousBackgroundAction"
            text: "Previous Background"
            shortcut: bar.liveKeysEnabled ? "Ctrl+Left" : ""
            enabled: BackgroundSequence.canStep
            onTriggered: Commands.run("prev_background")
        }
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
        // No separator: on macOS About Visualis moves to the app menu.
        Action {
            objectName: "revealLogAction"
            text: "Reveal Log…"
            enabled: AppLog.filePath !== ""
            onTriggered: AppLog.reveal()
        }
        Action {
            text: "About Visualis"
            onTriggered: bar.aboutRequested()
        }
    }
}
