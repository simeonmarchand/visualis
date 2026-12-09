pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Operator window: toolbar, safety banners, and 3-pane studio layout (the sidebar on the left,
// the current mode's view in the center, Live Preview + Layer Clear + OutputSettings on the
// right). Keys from #24; modes from #154; the menu bar and Settings from #260.
ApplicationWindow {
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
        for (const entry of modes)
            entry.view.commitPending()   // typing not yet saved
        Qt.quit()   // visible output windows would otherwise keep the app running
    }

    property bool rightRailVisible: true

    // The mode is which view fills the center. One entry per mode, in toolbar, Cmd+N and
    // stack order; each view keeps the contract `available`, `dialogOpen`, `commitPending()`.
    property string mode: "show"
    readonly property var modes: [
        { name: "show", label: "Show", icon: "show", view: showView },
        { name: "edit", label: "Edit", icon: "edit", view: editView },
        { name: "reflow", label: "Reflow", icon: "reflow", view: reflowView },
        { name: "theme", label: "Theme", icon: "palette", view: themeView }
    ]

    function viewFor(m: string): var {
        const entry = modes.find(e => e.name === m)
        return entry ? entry.view : null
    }

    // The song of the service item the operator last picked, until Edit or Reflow next opens
    // (#182, #185). They take the grid's song only for that pick, or when nothing is open: the
    // highlight may be left over from before Edit… or search opened another song, or follow the
    // live item.
    property string pickedServiceSong: ""
    // The same for a reading (#206), which Edit and Reflow open in readingEditor.
    property string pickedServiceReading: ""
    // Edit and Reflow show readingEditor's reading, not songSession's song.
    property bool editingReading: false

    // The selected item of the open service when it's a reading, else "".
    function selectedReadingId(): string {
        const item = ServiceList.inGrid ? ServiceList.items[ServiceList.selectedIndex] : undefined
        return item && item.kind === "scripture" ? item.id : ""
    }

    function setMode(m: string) {
        if ((m === "edit" || m === "reflow") && m !== mode) {
            const reading = pickedServiceReading
            pickedServiceReading = ""
            if (reading !== "" && reading === selectedReadingId()) {
                editReading(reading, m)
                return
            }
        }
        if ((m === "edit" || m === "reflow") && m !== mode && viewFor(m).available) {
            const gridSong = ServiceList.inGrid ? ServiceList.selectedSongId : ""
            const nothingOpen = !songSession.loaded && songSession.error === ""   // a failed open keeps its reason
            const picked = pickedServiceSong
            pickedServiceSong = ""
            if (gridSong !== "" && (gridSong === picked || nothingOpen)) {
                openSongIn(gridSong, m)
                return
            }
        }
        enterMode(m)
    }

    function enterMode(m: string) {
        const next = viewFor(m)
        if (m === mode || !next || !next.available)
            return
        viewFor(mode).commitPending()
        mode = m
        leaveTextFields()
    }

    // Focus on the current view, out of any text field, so the keys drive it again.
    function leaveTextFields() {
        if (activeFocusItem && (activeFocusItem instanceof TextInput || activeFocusItem instanceof TextEdit))
            activeFocusItem.focus = false
        viewFor(mode).forceActiveFocus()
    }

    // Opens reading `itemId` of the open service in Edit or Reflow (`m`).
    function editReading(itemId: string, m: string) {
        pickedServiceReading = ""
        viewFor(mode).commitPending()   // typing for the document open now goes to it
        readingEditor.itemId = itemId
        editingReading = true
        enterMode(m)
    }

    // Back to the song session; what was typed for the reading is applied, or reported, first.
    function leaveReading() {
        if (!editingReading)
            return
        viewFor(mode).commitPending()
        editingReading = false
    }

    function editSong(songId: string) {
        openSongIn(songId, "edit")
    }

    // `m` is "edit" or "reflow", the modes that edit the shared song session.
    function openSongIn(songId: string, m: string) {
        leaveReading()
        pickedServiceSong = ""
        if (songSession.songId !== songId)   // reopening it would drop the slides selected
            songSession.songId = songId
        SongLibrary.select(songId)   // the sidebar names the song being edited
        enterMode(m)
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
    // or an editor window is in front even Esc belongs to it. Only Show drives the live output
    // (liveKeysEnabled): in the other modes the keys edit.
    readonly property bool editingText: activeFocusItem instanceof TextInput || activeFocusItem instanceof TextEdit
    // The Settings window counts while it's the one in front: the keys are application-wide,
    // so typing there would otherwise drive the output. Back in this window they work again.
    readonly property bool dialogOpen: sidebar.dialogOpen || rightRail.dialogOpen
                                       || modes.some(e => e.view.dialogOpen)
                                       || aboutDialog.visible || settingsWindow.active
    readonly property bool keysEnabled: !editingText && !dialogOpen
    readonly property bool liveKeysEnabled: mode === "show" && keysEnabled

    Shortcut {
        sequences: ["Right", "Down", "Space", "PgDown"]   // clickers send Page Down / Page Up
        context: Qt.ApplicationShortcut
        enabled: root.liveKeysEnabled
        onActivated: Commands.run("next_slide")
    }
    Shortcut {
        sequences: ["Left", "Up", "PgUp"]
        context: Qt.ApplicationShortcut
        enabled: root.liveKeysEnabled
        onActivated: Commands.run("prev_slide")
    }
    Shortcut {
        sequence: "C"
        context: Qt.ApplicationShortcut
        enabled: root.liveKeysEnabled
        onActivated: Commands.run("clear_text")
    }
    Shortcut {
        sequence: "B"
        context: Qt.ApplicationShortcut
        enabled: root.liveKeysEnabled
        onActivated: Commands.run("clear_background")
    }
    Shortcut {
        sequence: "Esc"   // the panic key
        context: Qt.ApplicationShortcut
        enabled: root.liveKeysEnabled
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
        enabled: root.liveKeysEnabled && ServiceList.inGrid
        onActivated: ServiceList.goLive(ServiceList.selectedIndex)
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
            enabled: root.liveKeysEnabled
            onActivated: Commands.run("goto_group", letter)
        }
    }

    // Cmd+1..4 choose a mode, even while typing.
    Instantiator {
        model: root.modes
        delegate: Shortcut {
            required property var modelData
            required property int index
            sequence: "Ctrl+" + (index + 1)
            context: Qt.ApplicationShortcut
            enabled: !root.dialogOpen
            onActivated: root.setMode(modelData.name)
        }
    }

    // Cmd+F: the toolbar search, from any mode (#160).
    Shortcut {
        sequence: "Ctrl+F"
        context: Qt.ApplicationShortcut
        enabled: !root.dialogOpen
        onActivated: toolbar.focusSearch()
    }

    // The menu bar: the native one at the top of the screen on macOS, where Qt moves About,
    // Settings… and Quit into the app menu by their text; drawn in the window elsewhere.
    menuBar: MenuBar {
        Menu {
            title: "&File"
            MenuItem { action: settingsAction }
            Action {
                text: "About Visualis"
                onTriggered: aboutDialog.open()
            }
            MenuSeparator {}
            // Only Settings closes this way: closing the operator window quits the app.
            Action {
                text: "Close Window"
                shortcut: StandardKey.Close
                enabled: settingsWindow.active
                onTriggered: settingsWindow.close()
            }
            Action {
                text: "Quit Visualis"
                shortcut: StandardKey.Quit
                onTriggered: root.close()   // through onClosing, so typing is saved
            }
        }
        Menu {
            title: "&Edit"
            Action { text: "Undo"; shortcut: StandardKey.Undo; enabled: root.focusedText()?.canUndo ?? false; onTriggered: root.focusedText().undo() }
            Action { text: "Redo"; shortcut: StandardKey.Redo; enabled: root.focusedText()?.canRedo ?? false; onTriggered: root.focusedText().redo() }
            MenuSeparator {}
            Action { text: "Cut"; shortcut: StandardKey.Cut; enabled: root.focusedText() !== null; onTriggered: root.focusedText().cut() }
            Action { text: "Copy"; shortcut: StandardKey.Copy; enabled: root.focusedText() !== null; onTriggered: root.focusedText().copy() }
            Action { text: "Paste"; shortcut: StandardKey.Paste; enabled: root.focusedText()?.canPaste ?? false; onTriggered: root.focusedText().paste() }
            Action { text: "Select All"; shortcut: StandardKey.SelectAll; enabled: root.focusedText() !== null; onTriggered: root.focusedText().selectAll() }
        }
        Menu {
            title: "&Window"
            Action { text: "Minimize"; shortcut: "Ctrl+M"; enabled: root.frontWindow() !== null; onTriggered: root.frontWindow().showMinimized() }
            Action {
                text: "Zoom"
                enabled: root.frontWindow() !== null
                onTriggered: {
                    const w = root.frontWindow()
                    if (w.visibility === Window.Maximized)
                        w.showNormal()
                    else
                        w.showMaximized()
                }
            }
            MenuSeparator {}
            Action {
                text: "Visualis"
                onTriggered: {
                    root.raise()
                    root.requestActivate()
                }
            }
        }
    }

    Action {
        id: settingsAction
        objectName: "settingsAction"
        text: "Settings…"
        shortcut: StandardKey.Preferences
        onTriggered: {
            settingsWindow.show()
            settingsWindow.raise()
            settingsWindow.requestActivate()
        }
    }

    // The window with focus that has menus to act on: this one or Settings, not an output.
    function frontWindow(): var {
        return root.active ? root : settingsWindow.active ? settingsWindow : null
    }

    // The text field with focus in the front window, for the Edit menu; else null.
    function focusedText(): var {
        const w = frontWindow()
        const f = w ? w.activeFocusItem : null
        return f instanceof TextInput || f instanceof TextEdit ? f : null
    }

    SettingsWindow { id: settingsWindow }

    Dialog {
        id: aboutDialog
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        padding: 24
        standardButtons: Dialog.Ok
        Overlay.modal: Rectangle { color: Theme.scrim }
        background: Rectangle {
            radius: Theme.radiusLg
            color: Theme.bgElevated
            border.width: 1
            border.color: Theme.borderDefault
        }
        contentItem: ColumnLayout {
            spacing: Theme.xs
            Label { text: "Visualis"; font: Theme.fontTitle; color: Theme.textPrimary }
            Label { text: "Version " + Qt.application.version; font: Theme.fontCaption; color: Theme.textSecondary }
            Label { text: "Free software under the GNU GPL, version 3."; font: Theme.fontCaption; color: Theme.textSecondary }
        }
    }

    OutputWindow { id: audienceOutput; role: "audience" }
    OutputWindow { id: stageOutput; role: "stage" }

    // The song being edited, shared by the Edit and Reflow modes. Once it's deleted there's
    // nothing to edit: back to Show.
    SongEditor {
        id: songSession
        onEmptied: root.setMode("show")
    }
    // A reading of the open service, for Edit and Reflow (#206).
    PassageEditor {
        id: readingEditor
        objectName: "readingEditor"
        active: root.editingReading && (root.mode === "edit" || root.mode === "reflow")
    }
    Connections {
        target: ServiceList
        function onOperatorPicked() {
            root.pickedServiceReading = root.selectedReadingId()
            // Reflow keeps the sidebar, so an item picked there opens at once, using up the pick;
            // a later highlight on it isn't a new one.
            if (root.mode === "reflow" && root.pickedServiceReading !== "")
                root.editReading(root.pickedServiceReading, root.mode)
            else if (root.mode === "reflow" && ServiceList.selectedSongId !== "")
                root.openSongIn(ServiceList.selectedSongId, "reflow")
            else
                root.pickedServiceSong = ServiceList.selectedSongId
        }
    }
    // A song picked in the sidebar is what Edit and Reflow show again.
    readonly property string librarySong: SongLibrary.selectedId
    onLibrarySongChanged: if (librarySong !== "") leaveReading()

    Component.onCompleted: {
        OutputController.setOperatorWindow(root)
        OutputController.addOutput("audience", audienceOutput)
        OutputController.addOutput("stage", stageOutput)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Toolbar {
            id: toolbar
            mode: root.mode
            modes: root.modes
            title: showView.title
            subtitle: showView.subtitle
            anyLive: root.anyLive
            audienceAssigned: root.audienceAssigned
            connectedOutputs: root.connectedOutputs
            rightRailVisible: root.rightRailVisible
            onModeRequested: m => root.setMode(m)
            onTemplatesRequested: root.setMode("theme")
            onOutputsRequested: {
                if (root.mode === "edit")
                    root.setMode("show")
                root.rightRailVisible = true
                rightRail.scrollToTop()
            }
            onRightRailToggled: root.rightRailVisible = !root.rightRailVisible
            onSearchLeft: root.leaveTextFields()
            onSongEditRequested: songId => root.editSong(songId)
            onShowRequested: root.setMode("show")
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
                objectName: "sidebar"
                visible: root.mode !== "edit"
                mediaClicksGoLive: root.mode === "show"
                SplitView.preferredWidth: 270
                SplitView.minimumWidth: 220
                SplitView.maximumWidth: 420
                // Even the song already selected: Edit and Reflow show it again, not the reading.
                onSongPicked: root.leaveReading()
            }

            StackLayout {
                SplitView.fillWidth: true
                SplitView.minimumWidth: 360
                currentIndex: root.modes.findIndex(e => e.name === root.mode)

                ShowView {
                    id: showView
                    onEditRequested: songId => root.editSong(songId)
                    onReadingEditRequested: itemId => root.editReading(itemId, "edit")
                }
                EditView {
                    id: editView
                    session: songSession
                    readingSession: readingEditor
                    showsReading: root.editingReading
                    aspect: audienceOutput.visible && audienceOutput.width > 0 && audienceOutput.height > 0
                        ? audienceOutput.width / audienceOutput.height : 16 / 9
                    onThemeRequested: root.setMode("theme")
                    onShowRequested: root.setMode("show")
                }
                ReflowView {
                    id: reflowView
                    session: songSession
                    readingSession: readingEditor
                    showsReading: root.editingReading
                }
                ThemeView {
                    id: themeView
                    // The audience's shape once it's on a display; until then the usual 16:9.
                    aspect: audienceOutput.visible && audienceOutput.width > 0 && audienceOutput.height > 0
                        ? audienceOutput.width / audienceOutput.height : 16 / 9
                }
            }

            RightRail {
                id: rightRail
                visible: root.rightRailVisible && root.mode !== "edit"
                SplitView.preferredWidth: 300
                SplitView.minimumWidth: 250
                SplitView.maximumWidth: 420
                textLive: root.textLive
                backgroundLive: root.backgroundLive
                backgroundRestorable: root.backgroundRestorable
                anyLive: root.anyLive
                audienceAssigned: root.audienceAssigned
                stageAssigned: root.stageAssigned
                onTemplatesRequested: root.setMode("theme")
            }
        }
    }
}
