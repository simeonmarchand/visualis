pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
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

    onClosing: close => {
        if (!AirQuestions.requestQuit()) {   // it asks through quitAsked
            close.accepted = false
            return
        }
        for (const entry of modes)
            entry.view.commitPending()   // typing not yet saved
        Qt.quit()   // visible output windows would otherwise keep the app running
    }

    // The questions before an output closes or goes black (#580). They open in this window, which may be
    // behind Settings or minimized.
    LiveQuestionDialog {
        id: quitDialog
        objectName: "quitDialog"
        question: AirQuestions.quitTitle
        details: AirQuestions.quitMessage
        acceptText: "Quit"
        onAccepted: {
            AirQuestions.quitAnyway()
            root.close()
        }
    }
    Connections {
        target: AirQuestions
        function onQuitAsked() {
            root.bringForward()   // even if the question is open already
            quitDialog.open()
        }
    }
    OutputOffDialog {
        id: outputOffDialog
        objectName: "audienceOffDialog"
        onAboutToShow: root.bringForward()
    }

    property bool rightRailVisible: true

    // The mode is which view fills the center. One entry per mode, in toolbar, Cmd+N and
    // stack order. Each view implements the contract: `available` and `commitPending()`.
    property string mode: "show"
    readonly property var modes: [
        { name: "show", label: "Show", icon: "show", view: showView },
        { name: "edit", label: "Edit", icon: "edit", view: editView, fillsWindow: true },
        { name: "reflow", label: "Reflow", icon: "reflow", view: reflowView },
        { name: "theme", label: "Theme", icon: "palette", view: themeView, fillsWindow: true }
    ]

    // A mode with `fillsWindow` has three panes of its own. They need the space that the sidebar and
    // the rail take up.
    readonly property bool editorFillsWindow: modes.some(e => e.name === mode && e.fillsWindow === true)

    function viewFor(m: string): var {
        const entry = modes.find(e => e.name === m)
        return entry ? entry.view : null
    }

    // Edit and Reflow show readingEditor's reading, not songSession's song.
    property bool editingReading: false
    // The item that File > Print… prints (#432). In Show it is the open service. In Edit and Reflow it is
    // the song being edited. It is null when there is nothing to print.
    readonly property var printTarget: {
        if (mode === "show" && ServiceList.openId !== "")
            return { kind: SheetPrinter.Service, id: ServiceList.openId, title: ServiceList.openTitle }
        if ((mode === "edit" || mode === "reflow") && !editingReading && songSession.loaded)
            return { kind: SheetPrinter.Song, id: songSession.songId, title: songSession.title }
        return null
    }

    // How the window was shown before it was minimized, so restoring keeps Zoom or full screen.
    property int restoreVisibility: Window.Windowed
    onVisibilityChanged: {
        if (visibility !== Window.Minimized && visibility !== Window.Hidden)
            restoreVisibility = visibility
    }

    function bringForward() {
        if (root.visibility === Window.Minimized)   // raise() doesn't restore it
            root.visibility = root.restoreVisibility
        root.raise()
        root.requestActivate()
    }

    function setMode(m: string) {
        const next = viewFor(m)
        const target = ServiceList.takeEditTarget(m, mode, next ? next.available : false,
                                                  songSession.loaded || songSession.error !== "")
        if (target.kind === "reading") {
            editReading(target.id, m)
            return
        }
        if (target.kind === "song") {
            heldTypingDialog.forPick = true   // takeEditTarget used up the pick
            openSongIn(target.id, m)
            heldTypingDialog.forPick = heldTypingDialog.visible
            return
        }
        enterMode(m)
    }

    function enterMode(m: string) {
        const next = viewFor(m)
        if (m === mode || !next || !next.available)
            return
        // Edit opens the song picked in the Songs list, if there is one (SongSessionView).
        const editing = SongLibrary.selectedId !== "" ? SongLibrary.selectedId : songSession.songId
        if (m === "edit" && !editingReading && heldTypingDialog.ask(editing))
            return   // it opens Edit once it's answered
        viewFor(mode).commitPending()
        mode = m
        leaveTextFields()
    }

    // Focus on the current view, out of any text field, so the keys drive it again.
    function leaveTextFields() {
        if (editingText)
            activeFocusItem.focus = false
        viewFor(mode).forceActiveFocus()
    }

    // For when a job's dialog closes (#613). Qt gives the focus back to the text field that had it before, where the
    // live keys would type. The typed text stays. The Print dialog can close itself under a question, such as Quit.
    // The question then keeps the focus, and the field is left once the question closes.
    function leaveFieldAfterJob() {
        leavesFieldAfterQuestion = mode === "show" && OpenDialogs.question !== null
        if (mode === "show" && !leavesFieldAfterQuestion)
            leaveTextFields()
    }
    property bool leavesFieldAfterQuestion: false
    Connections {
        target: OpenDialogs
        enabled: root.leavesFieldAfterQuestion
        function onQuestionChanged() { Qt.callLater(root.leaveFieldAfterJob) }   // once the focus is back in the field
    }

    // Opens reading `itemId` of the open service in Edit or Reflow (`m`).
    function editReading(itemId: string, m: string) {
        ServiceList.clearEditPick()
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

    // Media dropped on a song slide's tile in Show mode (#513). It goes through the song editor that
    // Edit shows, so Edit opens on that slide and Undo in Edit reverts the drop.
    function setSlideBackground(songId: string, slideKey: string, assetId: string) {
        if (selectSlides(songId, [slideKey]))
            songSession.setSlideBackground(assetId)
    }

    // The session deletes the song it holds, so it drops that song's edits too.
    function deleteSong(songId: string) {
        if (songSession.songId === songId)
            songSession.deleteSong()
        else
            SongLibrary.removeSong(songId)
    }

    // Selects slides of song `songId` in the song session, before Show mode acts on them for a drop (#513)
    // or the right-click menu (#514, and #567 for several). This replaces an earlier pick in the sidebar or a
    // reading that Edit showed. Returns false and changes nothing if the session refused it.
    function selectSlides(songId: string, slideKeys: list<string>): bool {
        if (!songSession.selectSlidesOf(songId, slideKeys))
            return false
        showEditing(songId)
        return true
    }

    // Edit and Reflow show song `songId` from the song session next.
    function showEditing(songId: string) {
        leaveReading()
        ServiceList.clearEditPick()
        SongLibrary.select(songId)   // the sidebar names the song being edited
    }

    // `m` is "edit" or "reflow", the modes that edit the shared song session.
    function openSongIn(songId: string, m: string) {
        if (m === "edit" && heldTypingDialog.ask(songId))
            return   // before anything switches; it opens Edit once it's answered
        openInSession(songId)
        enterMode(m)
    }

    function openInSession(songId: string) {
        showEditing(songId)
        if (songSession.songId !== songId)   // reopening it would drop the slides selected
            songSession.songId = songId
    }

    // The live slide's place in Show: an item of the live service, a library song or a looked-up passage.
    readonly property string liveSongId: LiveState.itemId === "" ? LiveState.songId : ""
    readonly property bool canShowLive: LiveState.fromNoService || liveSongId !== ""
        || (ServiceList.openId === LiveState.liveServiceId ? ServiceList.items.some(i => i.id === LiveState.itemId)
                                                           : ServiceList.services.some(s => s.id === LiveState.liveServiceId))
    // Lists what's live in Show, scrolled to the live slide (#572). It changes nothing on screen. For a service's item,
    // this is the sidebar's go-to-live dot and then a click on the item.
    function showLive() {
        setMode("show")
        if (LiveState.fromNoService) {
            PassageLookup.listLive()
        } else if (liveSongId !== "") {
            SongLibrary.select(liveSongId)
            ServiceList.showLibrarySong()
        } else {
            sidebar.showLiveService()
            const index = ServiceList.items.findIndex(i => i.id === LiveState.itemId)
            if (index >= 0)   // it can be gone from a service that wasn't open
                ServiceList.pick(index)
        }
    }

    // Edit Stage… opens the template that the stage output uses (#559).
    function editStage() {
        setMode("theme")
        themeView.editStage()
    }

    readonly property bool textLive: LiveState.hasContent
    readonly property bool backgroundLive: LiveState.backgroundId !== "" && !LiveState.backgroundCleared
    readonly property bool backgroundRestorable: LiveState.backgroundId !== "" && LiveState.backgroundCleared
    readonly property bool lowerThirdLive: LiveState.hasLowerThird
    readonly property bool propsLive: LiveState.props.count > 0
    readonly property bool anyLive: textLive || backgroundLive || lowerThirdLive || propsLive
    // Whether Clear All has something to clear. It also removes a cover (#360) and a test pattern (#426).
    readonly property bool clearable: anyLive || LiveState.cover !== LiveState.None
                                      || TestPattern.kind !== TestPattern.None

    // Keys (#24). Application-wide, so they work whichever window has focus; buttons, lists,
    // and the grid don't take focus, so Space never presses a button instead (P1 keyboard
    // test, row 8). While typing in a text field the keys type instead, and while a dialog
    // or an editor window is in front even Esc belongs to it. Only Show drives the live output
    // (liveKeysEnabled): in the other modes the keys edit.
    readonly property bool editingText: activeFocusItem instanceof TextInput || activeFocusItem instanceof TextEdit
    // VDialog, VColorDialog, VMenu and VComboBox count themselves in OpenDialogs (#280, #283,
    // #449), so a new dialog, menu or combo box needs no code here.
    readonly property bool dialogOpen: OpenDialogs.count > 0
    // The keys are application-wide, so only the windows listed here may drive them: typing in
    // any other (Settings, #260) mustn't change the output. The outputs can take focus too.
    readonly property bool keysWindowActive: active || audienceOutput.active || stageOutput.active
                                              || livestreamOutput.active || outputsInWindows.front !== null
    readonly property bool keysEnabled: keysWindowActive && !editingText && !dialogOpen
    // These keep working while a dialog with duringService is open (#580, #613). Esc closes it. Return closes it
    // only if it has returnCancels.
    readonly property bool liveKeysEnabled: mode === "show" && keysWindowActive && !editingText && !OpenDialogs.stopsLiveKeys
    // Whether the Edit menu can act on slides and templates (#558). Only this window has them, so these
    // keys don't work from an output. The live keys do.
    readonly property bool editCommandsEnabled: active && !dialogOpen
    // A colour picker (#442) or a Settings dialog (#614) left open would block the output keys. Going back to
    // a window that the output keys drive cancels it. Changing mode also cancels it, which covers a picker
    // that never took the focus.
    // Going back also ends MIDI learn mode (#382), so a Learn left on in Settings can't take a live cue.
    // Switching to Ableton to send the cue doesn't end it.
    onKeysWindowActiveChanged: {
        if (!keysWindowActive)
            return
        OpenDialogs.cancelUnattended(null)
        InputMappings.cancelLearn()
    }
    onModeChanged: {
        OpenDialogs.cancelUnattended(null)
        root.forgetPickedSlide()   // typing in Reflow moves slides without a lyricsReset
    }

    // A key that acts once per press, however long it is held (#579, #587). Use it for every key that
    // must not repeat, such as a toggle. It receives the repeats of a held key and ignores them, so
    // nothing else receives them.
    component PressShortcut: Shortcut {
        context: Qt.ApplicationShortcut
        autoRepeat: false
    }

    // The live keys come from the mapping profile this computer uses (#381), which the Mappings
    // pane in Settings edits. The default profile has the keys Visualis always had. The arrows,
    // Space, Page Down and Page Up step, and clickers send Page Down and Page Up. C, B and Esc
    // clear, period shows black, and F12 and L show the logo.
    Instantiator {
        model: InputMappings.keyRows
        delegate: Shortcut {
            required property var modelData
            sequence: modelData.key
            context: Qt.ApplicationShortcut
            autoRepeat: modelData.repeats
            enabled: root.liveKeysEnabled && !(root.dialogOpen && modelData.key === "Esc")
            onActivated: Commands.run(modelData.command, modelData.argument)
        }
    }
    // The dialog's own keys work only while its window has the focus, not while an output's window has it.
    PressShortcut {
        sequence: "Esc"
        enabled: root.keysWindowActive && !root.active && OpenDialogs.question !== null
        onActivated: OpenDialogs.question.reject()
    }
    PressShortcut {
        sequences: ["Return", "Enter"]
        enabled: root.keysWindowActive && !root.active && (OpenDialogs.question?.returnCancels ?? false)
        onActivated: OpenDialogs.question.reject()
    }
    // While typing, Esc only leaves the field: a stray Esc mid-word mustn't blank the screen.
    Shortcut {
        sequence: "Esc"
        context: Qt.ApplicationShortcut
        enabled: root.keysWindowActive && root.editingText && !root.dialogOpen
        onActivated: root.leaveTextFields()
    }
    // Keys for the service (#51). Return takes the selected item live. For an item that is already live,
    // see ServiceList::takeSelectedLive (#579). If Return closes a dialog and is still held, it doesn't
    // take the item live. Option+Up/Down moves the item, except in Edit and Theme modes, where the
    // service is off screen (#554, #557). In Theme mode, Option also turns off snapping while a box is
    // dragged.
    PressShortcut {
        sequences: ["Return", "Enter"]
        enabled: root.liveKeysEnabled && !root.dialogOpen && ServiceList.inGrid
        onActivated: ServiceList.takeSelectedLive(TestPattern.coveredRoles.includes("audience"))
    }
    Shortcut {
        sequence: "Alt+Up"
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled && !root.editorFillsWindow && ServiceList.selectedIndex > 0
        onActivated: {
            root.bringForward()
            ServiceList.moveItem(ServiceList.selectedIndex, ServiceList.selectedIndex - 1)
        }
    }
    Shortcut {
        sequence: "Alt+Down"
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled && !root.editorFillsWindow && ServiceList.selectedIndex >= 0
        onActivated: {
            root.bringForward()
            ServiceList.moveItem(ServiceList.selectedIndex, ServiceList.selectedIndex + 1)
        }
    }
    // Theme mode deletes a template's box itself (#553), so clicking a box leaves nothing picked here.
    DeleteShortcut { target: root }
    // Shift plus a group's hot key, set in the Groups pane in Settings (#429), jumps to the next
    // group with that key. By default the key is the group's first letter, so Shift+C goes to the
    // next Chorus and Shift+V to the next Verse. It doesn't repeat, because a held key would keep
    // jumping through the song's groups.
    Instantiator {
        model: 26
        delegate: PressShortcut {
            required property int index
            readonly property string letter: String.fromCharCode(65 + index)
            sequence: "Shift+" + letter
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
            enabled: root.keysWindowActive && !root.dialogOpen
            onActivated: {
                root.bringForward()
                root.setMode(modelData.name)
            }
        }
    }

    // Cmd+Shift+1 and Cmd+Shift+2 turn the audience and stage outputs off and on (#422).
    // ProPresenter uses Cmd+1 and Cmd+2 for this, but here those keys switch modes.
    PressShortcut {
        sequence: "Ctrl+Shift+1"
        enabled: root.keysWindowActive && !root.dialogOpen
        onActivated: outputOffDialog.toggle("audience")
    }
    PressShortcut {
        sequence: "Ctrl+Shift+2"
        enabled: root.keysWindowActive && !root.dialogOpen
        onActivated: outputOffDialog.toggle("stage")
    }
    // Cmd+Shift+L turns the livestream output off and on (#386), once it has a display. Cmd+Shift+3 is
    // the macOS screenshot key, so it never reaches the app.
    PressShortcut {
        sequence: "Ctrl+Shift+L"
        enabled: root.keysWindowActive && !root.dialogOpen && OutputController.chosen.includes("livestream")
        onActivated: outputOffDialog.toggle("livestream")
    }

    // Cmd+F: the toolbar search, from any mode (#160).
    Shortcut {
        sequence: "Ctrl+F"
        context: Qt.ApplicationShortcut
        enabled: root.keysWindowActive && !root.dialogOpen
        onActivated: {
            root.bringForward()   // from an output, or what's typed would run the live keys
            toolbar.focusSearch()
        }
    }

    menuBar: AppMenuBar {
        id: appMenuBar
        operatorWindow: root
        settingsWindow: settings
        outputInWindow: outputsInWindows.front
        // The native menu bar isn't blocked by a modal dialog. A library that couldn't open can't
        // keep an imported service, as for the Services +.
        libraryActionsEnabled: !root.dialogOpen && SongLibrary.error === ""
        liveKeysEnabled: root.liveKeysEnabled
        // A reading's slides aren't editable, so a reading has no undo history. A modal dialog
        // doesn't block the native menu bar, so the editor's history is off while one is open. A
        // text field in the dialog keeps its own undo.
        editHistory: root.dialogOpen ? null
            : root.mode === "theme" ? themeView.templateEditor
            : root.editingReading ? null
            : root.mode === "edit" ? songSession
            : root.mode === "reflow" ? reflowView.typing : null
        onUndoRequested: undoDialog.undo(appMenuBar.editHistory)
        onRedoRequested: undoDialog.redo(appMenuBar.editHistory)
        pickedSlide: PickedSlide {
            id: editMenuSlide
            session: songSession
            active: root.editCommandsEnabled
        }
        onSlideCommandRequested: command => {
            if (editMenuSlide.inEdit)
                editView.runOnSlide(command, editMenuSlide.slideKey)
            else
                showView.runOnSlide(command, editMenuSlide.songId, editMenuSlide.slideKey)
        }
        canDuplicateTemplate: root.editCommandsEnabled && root.mode === "theme"
        onDuplicateTemplateRequested: themeView.duplicateTemplate()
        canSelectAllSlides: root.editCommandsEnabled
                            && (root.mode === "show" ? showView.canSelectSlides
                                : root.mode === "edit" && !root.editingReading && songSession.loaded)
        onSelectAllSlidesRequested: {
            if (root.mode === "show") {
                showView.selectAllSlides()
                return
            }
            DeleteKey.forget("slide")   // no one slide is the selected one any more
            songSession.selectAllSlides()
        }
        // These open dialogs in this window. Raise it first, or they open behind Settings.
        onAboutRequested: {
            root.bringForward()
            aboutDialog.open()
        }
        onNewServiceRequested: {
            root.bringForward()
            sidebar.newService()
        }
        onNewSongRequested: {
            root.bringForward()
            sidebar.newSong()
        }
        onImportFromPlanningCenterRequested: {
            root.bringForward()
            sidebar.importFromPlanningCenter()
        }
        onImportPowerPointRequested: {
            root.bringForward()
            converterDialog.open()
        }
        onExportLibraryRequested: {
            root.bringForward()
            if (!exportLibraryDialog.showUnread())
                exportLibraryFolderDialog.open()
        }
        // Every library has the built-in templates, so they can't be exported.
        canExportTemplate: root.mode === "theme" && themeView.templateEditor.templateId !== ""
                           && !themeView.templateEditor.builtIn
        onExportTemplateRequested: {
            root.bringForward()
            const editor = themeView.templateEditor
            exportItemFolderDialog.ask(exportLibraryDialog, ExportItem.Template, editor.templateId, editor.name)
        }
        canPrint: root.printTarget !== null
        onPrintRequested: {
            root.bringForward()
            root.viewFor(root.mode).commitPending()   // so typing in a field is printed, a new title too
            const target = root.printTarget
            if (target)
                printDialog.ask(target.kind, target.id, target.title)
        }
        onImportLibraryRequested: {
            root.bringForward()
            importLibraryFolderDialog.open()
        }
        onSongUsageReportRequested: {
            root.bringForward()
            songUsageDialog.start()
        }
    }
    SettingsWindow {
        id: settings
        operatorWindow: root
        onOutputWindowRequested: role => outputsInWindows.open(role)
    }
    AboutDialog { id: aboutDialog }
    UndoDialog {
        id: undoDialog
        objectName: "undoDialog"
    }
    HeldTypingDialog {
        id: heldTypingDialog
        objectName: "heldTypingDialog"
        property bool forPick: false
        property var before: null   // what was open, for Cancel after an Apply that couldn't save
        onOpening: songId => {
            before = before ?? { song: songSession.songId, picked: SongLibrary.selectedId, reading: root.editingReading }
            root.openInSession(songId)
        }
        onRejected: {
            if (before) {
                HeldTyping.withdrawApply(songId)   // a busy library may not have taken it yet
                if (songSession.songId !== before.song)   // reopening a song clears its undo steps
                    songSession.songId = before.song
                SongLibrary.select(before.picked)
                root.editingReading = before.reading
            }
            pickAgain()
            forget()
        }
        // A slide key in Show can end the song while this asks. Edit would stop the live keys. After an Apply,
        // its song stays open, so Undo can take it back.
        onNothingLeft: songId => {
            if (root.mode !== "show") {
                settled(songId)
                return
            }
            pickAgain()
            forget()
        }
        // So that Edit asks about the picked song again. The selection may have followed another item live.
        function pickAgain() {
            if (forPick && ServiceList.items[ServiceList.selectedIndex]?.songId === songId)
                ServiceList.pick(ServiceList.selectedIndex)
        }
        onSettled: songId => {
            forget()
            root.openSongIn(songId, "edit")
        }
        function forget() {
            before = null
            forPick = false
        }
    }
    ConverterDialog {
        id: converterDialog
        objectName: "converterDialog"
    }
    // A folder dialog inside the export dialog's popup has no window until the popup opens.
    FolderDialog {
        id: exportLibraryFolderDialog
        objectName: "exportLibraryFolderDialog"
        title: "Choose where to export the library"
        onAccepted: {
            if (LibraryExporter.exportTo(selectedFolder))
                exportLibraryDialog.open()
        }
    }
    // The folder dialog for "Export…" on one service, song, presentation or template (#430), and for "Export
    // Slides as Images…" (#606). It keeps the item it was opened for, because the selection can change while the
    // operator picks a folder.
    FolderDialog {
        id: exportItemFolderDialog
        objectName: "exportItemFolderDialog"
        property ExportDialog exportDialog   // its job does the export
        property int kind: ExportItem.Service
        property string itemId: ""
        property string itemTitle: ""
        function ask(exportDialog: ExportDialog, kind: int, itemId: string, itemTitle: string) {
            if (exportDialog.showUnread())
                return
            exportItemFolderDialog.exportDialog = exportDialog
            exportItemFolderDialog.kind = kind
            exportItemFolderDialog.itemId = itemId
            exportItemFolderDialog.itemTitle = itemTitle
            open()
        }
        title: "Choose where to export \"" + itemTitle + "\""
        onAccepted: {
            if (exportDialog.job.exportItem(kind, itemId, itemTitle, selectedFolder))
                exportDialog.open()
        }
    }
    SongUsageDialog {
        id: songUsageDialog
        objectName: "songUsageDialog"
    }
    PrintDialog {
        id: printDialog
        objectName: "printDialog"
        onClosed: root.leaveFieldAfterJob()
    }
    ExportDialog {
        id: exportLibraryDialog
        objectName: "exportLibraryDialog"
        job: LibraryExporter
        onClosed: root.leaveFieldAfterJob()
    }
    ExportDialog {
        id: slideExportDialog
        objectName: "slideExportDialog"
        job: SlideExporter
        onClosed: root.leaveFieldAfterJob()
    }
    // This is below everything else in the window, and it's there only while an export runs.
    Loader {
        z: -1
        active: SlideExporter.running
        sourceComponent: SlideExportCanvas {}
    }
    FolderDialog {
        id: importLibraryFolderDialog
        objectName: "importLibraryFolderDialog"
        title: "Choose a library export to add to this library"
        onAccepted: {
            if (LibraryImporter.importFrom(selectedFolder))
                importLibraryDialog.open()
        }
    }
    ImportLibraryDialog {
        id: importLibraryDialog
        objectName: "importLibraryDialog"
        onClosed: {
            root.leaveFieldAfterJob()
            if (LibraryImporter.needsLook && !reportRead)
                root.showImportOutcome()
        }
    }
    // An import whose dialog was hidden ends in a banner, not a dialog that would come up mid-service.
    Connections {
        target: LibraryImporter
        function onStatusChanged() {
            if (LibraryImporter.running)
                banners.libraryImportOutcome = ""
            else if (!importLibraryDialog.visible)
                root.showImportOutcome()
        }
    }
    function showImportOutcome() {
        const status = LibraryImporter.status
        banners.libraryImportNeedsLook = LibraryImporter.needsLook
        banners.libraryImportOutcome =
            status === LibraryImporter.Failed ? "The library import failed. See Details."
            : status === LibraryImporter.Cancelled
              ? (LibraryImporter.needsLook ? "The library import stopped. See Details." : "The library import was cancelled.")
            : LibraryImporter.hasProblems ? "The library import finished, but some things weren't imported. See Details."
            : LibraryImporter.hasWarnings ? "The library import finished, with some things worth a look. See Details."
            : "The library import finished."
    }
    PreserviceDialog {
        id: preserviceDialog
        onDisplaySettingsRequested: settings.bringToFront("Displays")
        onPlanUpdateRequested: {
            preserviceDialog.close()
            sidebar.updateFromPlanningCenter(ServiceList.openId)
        }
    }
    // The first-run setup (#353). Its folder dialog is out here, as the export's is.
    FirstRunDialog {
        onChooseFolderRequested: firstRunFolderDialog.open()
    }
    FolderDialog {
        id: firstRunFolderDialog
        objectName: "firstRunFolderDialog"
        title: "Choose the library's folder"
        onAccepted: LibraryLocation.useChosen(selectedFolder)
    }

    OutputWindow { id: audienceOutput; role: "audience" }
    OutputWindow { id: stageOutput; role: "stage" }
    OutputWindow { id: livestreamOutput; role: "livestream" }
    OutputsInWindows { id: outputsInWindows; operatorWindow: root }

    // The song being edited, shared by the Edit and Reflow modes. Once it's deleted there's
    // nothing to edit: back to Show.
    SongEditor {
        id: songSession
        onEmptied: root.setMode("show")
    }
    // A slide's key is its place in its group, so after an edit or an undo it can refer to another
    // slide (#557). "slide" is for Edit's list, and "showSlide" is for Show's tiles.
    function forgetPickedSlide() {
        DeleteKey.forget("slide")
        DeleteKey.forget("showSlide")
    }
    Connections {
        target: songSession
        function onLyricsReset() {
            root.forgetPickedSlide()
        }
        // Show listed the stored song until now, so its pick can name another slide (#560).
        function onHeldEditSaved() {
            DeleteKey.forget("showSlide")
        }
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
            if (root.mode !== "reflow")
                return
            // Reflow keeps the sidebar, so an item picked there opens at once, using up the pick;
            // a later highlight on it isn't a new one (#505).
            const picked = ServiceList.takeOperatorPick()
            if (picked.kind === "reading")
                root.editReading(picked.id, root.mode)
            else if (picked.kind === "song")
                root.openSongIn(picked.id, "reflow")
        }
    }
    // A song picked in the sidebar is what Edit and Reflow show again.
    readonly property string librarySong: SongLibrary.selectedId
    onLibrarySongChanged: if (librarySong !== "") leaveReading()

    Component.onCompleted: {
        OutputController.setOperatorWindow(root)
        OutputController.addOutput("audience", audienceOutput)
        OutputController.addOutput("stage", stageOutput)
        OutputController.addOutput("livestream", livestreamOutput)
    }

    ItemActions { id: serviceItemActions }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Toolbar {
            id: toolbar
            mode: root.mode
            modes: root.modes
            title: showView.title
            subtitle: showView.subtitle
            clearable: root.clearable
            rightRailVisible: root.rightRailVisible
            rightRailAvailable: !root.editorFillsWindow
            onModeRequested: m => root.setMode(m)
            onEditStageRequested: root.editStage()
            onOutputToggleRequested: role => outputOffDialog.toggle(role)
            onSettingsRequested: tab => settings.bringToFront(tab)
            onRightRailToggled: root.rightRailVisible = !root.rightRailVisible
            onSearchLeft: root.leaveTextFields()
            onSongEditRequested: songId => root.editSong(songId)
            onShowRequested: root.setMode("show")
        }

        Banners {
            id: banners
            onDisplaySettingsRequested: settings.bringToFront("Displays")
            libraryImportRunning: LibraryImporter.running && !importLibraryDialog.visible
            libraryExport: exportLibraryDialog
            slideExport: slideExportDialog
            onLibraryImportDetailsRequested: importLibraryDialog.open()
        }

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
                visible: !root.editorFillsWindow
                itemActions: serviceItemActions
                mediaClicksGoLive: root.mode === "show"
                SplitView.preferredWidth: 270
                SplitView.minimumWidth: 220
                SplitView.maximumWidth: 420
                // Even the song already selected: Edit and Reflow show it again, not the reading.
                onSongPicked: root.leaveReading()
                onSongDeleteAccepted: songId => root.deleteSong(songId)
                onServiceCreated: root.setMode("show")   // the other modes don't show it
                // Edit hides the sidebar, and Reflow opens the sidebar's picked song, so a new song opens there.
                onSongCreated: songId => {
                    if (root.mode === "edit" || root.mode === "reflow")
                        root.openSongIn(songId, root.mode)
                }
                onPlanningCenterSettingsRequested: settings.bringToFront("Planning Center")
                onPreserviceCheckRequested: preserviceDialog.check()
                onExportRequested: (kind, itemId, title) => exportItemFolderDialog.ask(exportLibraryDialog, kind, itemId, title)
                onSlidesExportRequested: (kind, itemId, title) => exportItemFolderDialog.ask(slideExportDialog, kind, itemId, title)
                onPrintRequested: (kind, itemId, title) => printDialog.ask(kind, itemId, title)
            }

            StackLayout {
                SplitView.fillWidth: true
                SplitView.minimumWidth: 360
                currentIndex: root.modes.findIndex(e => e.name === root.mode)

                ShowView {
                    id: showView
                    itemActions: serviceItemActions
                    onEditRequested: songId => root.editSong(songId)
                    onLabelSettingsRequested: settings.bringToFront("Labels")
                    onReadingEditRequested: itemId => root.editReading(itemId, "edit")
                    onSlideBackgroundDropped: (songId, slideKey, assetId) => root.setSlideBackground(songId, slideKey, assetId)
                    selectSlides: (songId, slideKeys) => root.selectSlides(songId, slideKeys)
                    session: songSession
                }
                EditView {
                    id: editView
                    session: songSession
                    readingSession: readingEditor
                    showsReading: root.editingReading
                    aspect: OutputController.audienceAspect
                    onThemeRequested: root.setMode("theme")
                    onLabelSettingsRequested: settings.bringToFront("Labels")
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
                    aspect: OutputController.audienceAspect
                    onShowRequested: root.setMode("show")
                }
            }

            RightRail {
                id: rightRail
                visible: root.rightRailVisible && !root.editorFillsWindow
                SplitView.preferredWidth: 300
                SplitView.minimumWidth: 250
                SplitView.maximumWidth: 420
                textLive: root.textLive
                backgroundLive: root.backgroundLive
                backgroundRestorable: root.backgroundRestorable
                lowerThirdLive: root.lowerThirdLive
                propsLive: root.propsLive
                anyLive: root.anyLive
                clearable: root.clearable
                canShowLive: root.canShowLive
                onShowLiveRequested: root.showLive()
                onEditStageRequested: root.editStage()
                onSettingsRequested: tab => settings.bringToFront(tab)
                onTransitionRequested: layer => {
                    root.setMode("show")   // Reflow shows the rail too, and the transitions are in Show
                    showView.editTransition(layer)
                }
                onTemplatesRequested: root.setMode("theme")
            }
        }
    }
}
