pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Operator window: toolbar, safety banners, and 3-pane studio layout (the sidebar on the left,
// the current mode's view in the center, Live Preview + Layer Clear + OutputSettings on the
// right). Keys from #24; modes from #154.
Window {
    id: root
    objectName: "operatorWindow"
    title: "Visualis"
    width: 1280
    height: 800
    minimumWidth: 900
    minimumHeight: 600
    visible: true
    color: Theme.bgWindow

    onClosing: {
        for (const m in views)
            views[m].commitPending()   // typing not yet saved
        Qt.quit()   // visible output windows would otherwise keep the app running
    }

    property bool rightRailVisible: true

    // The mode is which view fills the center: "show", "edit", "reflow" or "theme".
    property string mode: "show"
    readonly property var views: ({ show: showView, edit: editView, reflow: reflowView, theme: themeView })
    readonly property var modeAvailable: ({
        show: showView.available, edit: editView.available,
        reflow: reflowView.available, theme: themeView.available
    })

    function setMode(m: string) {
        if (m === mode || modeAvailable[m] !== true)
            return
        views[mode].commitPending()
        mode = m
        leaveTextFields()
    }

    // Focus on the current view, out of any text field, so the keys drive it again.
    function leaveTextFields() {
        views[mode].forceActiveFocus()
    }

    function editSong(songId: string) {
        editView.edit(songId)
    }

    readonly property bool textLive: LiveState.hasSlide && !LiveState.textCleared
    readonly property bool backgroundLive: LiveState.backgroundId !== "" && !LiveState.backgroundCleared
    readonly property bool backgroundRestorable: LiveState.backgroundId !== "" && LiveState.backgroundCleared
    readonly property bool anyLive: textLive || backgroundLive

    readonly property bool audienceAssigned: (OutputController.assignments["audience"] ?? "") !== ""
    readonly property bool stageAssigned: (OutputController.assignments["stage"] ?? "") !== ""
    readonly property int connectedOutputs: (audienceAssigned ? 1 : 0) + (stageAssigned ? 1 : 0)

    // Keys (#24). Application-wide, so they work whichever window has focus; buttons, lists,
    // and the grid don't take focus, so Space never presses a button instead (P1 keyboard
    // test, row 8). While typing in a text field the keys type instead, and while a dialog
    // or an editor window is in front even Esc belongs to it. Only Show drives the live output:
    // in the other modes the keys edit.
    readonly property bool editingText: activeFocusItem instanceof TextInput || activeFocusItem instanceof TextEdit
    readonly property bool dialogOpen: sidebar.dialogOpen || rightRail.dialogOpen || showView.dialogOpen
                                       || editView.dialogOpen || reflowView.dialogOpen || themeView.dialogOpen
    readonly property bool keysEnabled: mode === "show" && !editingText && !dialogOpen

    Shortcut {
        sequences: ["Right", "Down", "Space", "PgDown"]   // clickers send Page Down / Page Up
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled
        onActivated: Commands.run("next_slide")
    }
    Shortcut {
        sequences: ["Left", "Up", "PgUp"]
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled
        onActivated: Commands.run("prev_slide")
    }
    Shortcut {
        sequence: "C"
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled
        onActivated: Commands.run("clear_text")
    }
    Shortcut {
        sequence: "B"
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled
        onActivated: Commands.run("clear_background")
    }
    Shortcut {
        sequence: "Esc"   // the panic key
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled
        onActivated: Commands.run("clear_all")
    }
    // While typing, Esc only leaves the field: a stray Esc mid-word mustn't blank the screen.
    Shortcut {
        sequence: "Esc"
        context: Qt.ApplicationShortcut
        enabled: root.editingText && !root.dialogOpen
        onActivated: root.leaveTextFields()
    }
    // The service (#51): Return takes the selected item live; Option+Up/Down moves it.
    Shortcut {
        sequences: ["Return", "Enter"]
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled && ServiceList.inGrid
        onActivated: Commands.run("goto_item", ServiceList.selectedIndex)
    }
    Shortcut {
        sequence: "Alt+Up"
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled && ServiceList.selectedIndex > 0
        onActivated: ServiceList.moveItem(ServiceList.selectedIndex, ServiceList.selectedIndex - 1)
    }
    Shortcut {
        sequence: "Alt+Down"
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled && ServiceList.selectedIndex >= 0
        onActivated: ServiceList.moveItem(ServiceList.selectedIndex, ServiceList.selectedIndex + 1)
    }
    // Shift + a group's first letter: Shift+C the next Chorus, Shift+V the next Verse...
    Instantiator {
        model: 26
        delegate: Shortcut {
            required property int index
            readonly property string letter: String.fromCharCode(65 + index)
            sequence: "Shift+" + letter
            context: Qt.ApplicationShortcut
            enabled: root.keysEnabled
            onActivated: Commands.run("goto_group", letter)
        }
    }

    // Cmd+1..4 choose a mode, even while typing. Cmd+F is kept for search.
    Instantiator {
        model: ["show", "edit", "reflow", "theme"]
        delegate: Shortcut {
            required property string modelData
            required property int index
            sequence: "Ctrl+" + (index + 1)
            context: Qt.ApplicationShortcut
            enabled: !root.dialogOpen
            onActivated: root.setMode(modelData)
        }
    }

    OutputWindow { id: audienceOutput; role: "audience" }
    OutputWindow { id: stageOutput; role: "stage" }

    // The song being edited, shared by the Edit and Reflow modes.
    SongEditor { id: songSession }

    Component.onCompleted: {
        OutputController.setOperatorWindow(root)
        OutputController.addOutput("audience", audienceOutput)
        OutputController.addOutput("stage", stageOutput)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Toolbar {
            mode: root.mode
            modeAvailable: root.modeAvailable
            title: showView.title
            subtitle: showView.subtitle
            anyLive: root.anyLive
            audienceAssigned: root.audienceAssigned
            connectedOutputs: root.connectedOutputs
            rightRailVisible: root.rightRailVisible
            onModeRequested: m => root.setMode(m)
            onTemplatesRequested: themeView.open()
            onOutputsRequested: {
                root.rightRailVisible = true
                rightRail.scrollToTop()
            }
            onRightRailToggled: root.rightRailVisible = !root.rightRailVisible
        }

        Banners {}

        // 3-Pane Studio SplitView
        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Horizontal

            handle: VSplitHandle {
                splitOrientation: Qt.Horizontal
            }

            Sidebar {
                id: sidebar
                SplitView.preferredWidth: 270
                SplitView.minimumWidth: 220
                SplitView.maximumWidth: 420
            }

            StackLayout {
                SplitView.fillWidth: true
                SplitView.minimumWidth: 360
                currentIndex: ["show", "edit", "reflow", "theme"].indexOf(root.mode)

                ShowView {
                    id: showView
                    onEditRequested: songId => root.editSong(songId)
                }
                EditView {
                    id: editView
                    session: songSession
                }
                ReflowView {
                    id: reflowView
                }
                ThemeView {
                    id: themeView
                    // The audience's shape once it's on a display; until then the usual 16:9.
                    aspect: audienceOutput.visible && audienceOutput.height > 0 ? audienceOutput.width / audienceOutput.height : 16 / 9
                }
            }

            RightRail {
                id: rightRail
                visible: root.rightRailVisible
                SplitView.preferredWidth: 300
                SplitView.minimumWidth: 250
                SplitView.maximumWidth: 420
                textLive: root.textLive
                backgroundLive: root.backgroundLive
                backgroundRestorable: root.backgroundRestorable
                anyLive: root.anyLive
                audienceAssigned: root.audienceAssigned
                stageAssigned: root.stageAssigned
                onTemplatesRequested: themeView.open()
            }
        }
    }
}
