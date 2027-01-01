pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Theme mode, where the user edits templates (#94, plan 5.4). It is laid out like Edit mode's slide
// editor (#554):
// Left: the templates by kind, and the selected template's boxes (TemplateList).
// Center: the template at its own shape, or its output's if it has none, with the selected box's frame
//         (TemplateCanvas).
// Right: the Template, Box and Text tabs, and the sample text (TemplateInspector).
// This view connects the panes to the editor and handles the keys. Every change saves automatically.
Item {
    id: view
    objectName: "themeView"

    // The audience output's width / height; the operator window sets it.
    property real aspect: 16 / 9

    property bool available: true
    // The Box controls' aspect-ratio lock (#400). It applies to both the canvas and the size fields and isn't saved.
    property bool aspectLocked: false
    // Used by Edit > Undo and Redo (#404).
    readonly property TemplateEditor templateEditor: editor

    signal showRequested()

    // Out of every field first, so a number or name still being typed is applied (a close
    // or a click on a list row or icon button doesn't take focus, and the next key would
    // edit the next template). Then the name, then the edits. Never waits: a busy library
    // keeps them pending and retries (TemplateEditor::commit); at quit the editor waits and
    // logs what it can't save.
    function commitPending() {
        view.forceActiveFocus()
        inspector.applyName()
        editor.flush()
    }

    // A busy library keeps this template selected with its edits (TemplateEditor::select).
    function pick(templateId: string) {
        commitPending()
        endPick()   // also for the open template's row, which the keys then mean
        editor.templateId = templateId
    }

    // Edit Stage… (#559) selects the template that the stage output draws now and shows it in the list.
    function editStage() {
        pick(StageLayout.drawnId)
        editor.setKindOpen("stage", true)   // its section may be closed if the template was already selected
        templateList.showStageSelection()
    }

    // What the keys act on (#642): Copy and Duplicate act on the box that looks selected. Cut and Delete act on a box
    // only right after the user clicked, pasted or duplicated it. A click on a template or the empty slide ends both, and
    // so does leaving Theme mode. Duplicate is then for the template.

    // The box the user last picked, as "templateId|regionId". Delete and Cut act only on that
    // box (#553), not on one the editor selected: the first box a template opens with, the next
    // box after a removal, or another box an undo selects. It's cleared when another box is
    // selected, so an undo that selects the box again, or a later box with its id, isn't picked.
    property string boxKeysTarget: ""
    readonly property bool boxArmed: boxKeysTarget === selectedTarget
    readonly property string selectedTarget: editor.templateId + "|" + editor.regionId

    onSelectedTargetChanged: boxKeysTarget = ""   // markPicked sets it after the selection

    // Whether the user is working on this template's boxes, so that Copy and Duplicate act on the selected one. A
    // template always has a box selected, and it can be one that the user never touched.
    property bool boxInUse: false

    function endPick() {
        boxKeysTarget = ""
        boxInUse = false
    }
    onVisibleChanged: endPick()
    readonly property string templateId: editor.templateId
    onTemplateIdChanged: endPick()

    // Delete and Cut's key work while the view itself has focus (#553). They don't while a control such as a combo box
    // has it. The keys of Copy and Duplicate do, unless the user is typing. Paste needs no selected box.
    readonly property bool cutKeyMeansBox: boxArmed && view.Window.activeFocusItem === view
    readonly property bool copyKeyMeansBox: boxInUse && !typing
    // An open right-click menu has the focus, but the user is still typing in the field that had it before (#573).
    readonly property bool typing: _lastField?.FieldFocus.active ?? false
    property Item _lastField: null
    readonly property Item _focused: view.Window.activeFocusItem
    on_FocusedChanged: {
        if (_focused instanceof TextInput || _focused instanceof TextEdit)
            _lastField = _focused
    }
    // The box for the Edit menu's Cut, and the one for its Copy and Duplicate, as in TemplateEditor.regions, or null.
    readonly property var cutBox: cutKeyMeansBox ? selectedBox : null
    readonly property var pickedBox: copyKeyMeansBox ? selectedBox : null
    readonly property var selectedBox: regions.find(r => r.id === editor.regionId) ?? null

    // Runs "cut", "copy" or "duplicate" on the selected box, or runs "paste" (#642). Like Delete, these don't ask for
    // confirmation. The new box counts as clicked, so pressing the key again makes another copy of it. After a cut, a
    // second Cut can't remove the next box, since the user didn't click it.
    function runOnBox(command: string) {
        if (canvas.dragging)
            return
        const box = editor.regionId
        commitPending()
        if (command !== "paste" && editor.regionId !== box)
            return   // the library refused the last edit, and the editor now shows another box
        if (command === "cut") {
            if (editor.cutRegion())
                boxKeysTarget = ""
        } else if (command === "copy") {
            editor.copyRegion()
        } else {
            const added = command === "paste" ? editor.pasteRegion() : editor.duplicateRegion()
            if (added !== "")
                markPicked(added)
        }
    }

    // Called by the Edit menu's Duplicate (#558).
    function duplicateTemplate() {
        templateList.duplicateTemplate()
    }

    // Picking a box on the canvas or in a box list goes through here.
    function focusBoxes(regionId: string) {
        commitPending()
        editor.regionId = regionId
        markPicked(regionId)
    }

    // If the library refused an edit, the box can be gone, and the editor then shows one that the user didn't pick.
    function markPicked(regionId: string) {
        boxKeysTarget = editor.regionId === regionId ? selectedTarget : ""
        boxInUse = true
        DeleteKey.pickKey("", view)   // Delete is for the box now, not for the template clicked before (#557)
        inspector.showBoxTab()
    }

    TemplateEditor { id: editor }

    // A drag takes focus (commitPending), so Escape reaches here.
    Keys.onEscapePressed: event => {
        if (canvas.dragging)
            canvas.cancelDrag()
        else
            event.accepted = false
    }

    // Shared by the trash button and the Delete key.
    function removeBox() {
        if (!editor.regionRemovable)
            return
        const box = editor.regionId
        commitPending()
        if (editor.regionId === box)   // as in runOnBox
            editor.removeRegion()
        boxKeysTarget = ""
    }

    // Delete or Backspace removes the selected box (#553) if the user picked it (focusBoxes).
    // Picking a template, New and Duplicate also give the view focus (commitPending), but not the
    // key. When a focused control, such as a combo box, doesn't accept the key, Qt passes the key
    // to the view, and cutKeyMeansBox is then false. The handler also ignores a held key's repeats.
    Keys.onPressed: event => {
        const removeKey = event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace
        const hasMod = (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) !== 0
        if (!removeKey || hasMod || canvas.dragging || !view.cutKeyMeansBox)
            return
        if (!event.isAutoRepeat)
            view.removeBox()
        event.accepted = true
    }

    // The editor needs the output's width divided by its height to work out the canvas's shape (#401, #437).
    Binding {
        target: view.templateEditor
        property: "outputAspect"
        value: editor.kind === "stage" ? OutputController.aspects.stage : view.aspect
        restoreMode: Binding.RestoreNone
    }
    // Read once per change: each read of editor.regions builds the list anew.
    readonly property var regions: editor.regions

    TemplateBoxMenu {
        id: boxMenu
        objectName: "templateBoxMenu"
        editor: view.templateEditor
        regions: view.regions
        cutKeyMeansBox: view.cutKeyMeansBox
        copyKeyMeansBox: view.copyKeyMeansBox
        typing: view.typing
        onBoxPicked: id => view.focusBoxes(id)
        onRenameRequested: id => templateList.renameBox(id)
        onRemoveRequested: view.removeBox()
        onCommandRequested: command => view.runOnBox(command)
    }

    TemplateSurfaceMenu {
        id: templateSpaceMenu
        objectName: "templateSurfaceMenu"
        editor: view.templateEditor
        typing: view.typing
        onBoxAddRequested: source => {
            view.commitPending()
            templateList.addBox(source)
        }
        onBoxPasteRequested: view.runOnBox("paste")
        onBackgroundRequested: {
            view.commitPending()
            inspector.pickBackground()
        }
        onDuplicateRequested: templateList.duplicateTemplate()
    }

    DeleteConfirm {
        id: confirmDelete
        objectName: "confirmDeleteTemplate"
        title: "Delete \"" + editor.name + "\"?"
        // Set as it opens: a binding re-lays the closed dialog out on every template picked.
        function ask(note: string) {
            confirmDelete.message = note
            open()
        }
        onAccepted: editor.remove()
    }

    EditorSplit {
        anchors.fill: parent

        leftPane: TemplateList {
            id: templateList
            anchors.fill: parent
            editor: view.templateEditor
            regions: view.regions
            boxMenuFor: id => boxMenu.forBox(id)
            spaceMenu: templateSpaceMenu
            onRenameRequested: inspector.editName()
            onBeforeMutate: view.commitPending()
            onTemplatePicked: id => view.pick(id)
            onTemplateAdded: inspector.openTab("template")
            onDeleteRequested: note => confirmDelete.ask(note)
            onBoxPicked: id => view.focusBoxes(id)
            onBoxAdded: inspector.openTab("box")   // where its name and text are
            onBoxUsed: view.boxInUse = true
            onBoxRemoveRequested: view.removeBox()
        }

        canvasPane: TemplateCanvas {
            id: canvas
            anchors.fill: parent
            editor: view.templateEditor
            regions: view.regions
            aspect: view.templateEditor.canvasAspect
            aspectLocked: view.aspectLocked
            boxMenuFor: id => boxMenu.forBox(id)
            surfaceMenu: templateSpaceMenu
            onBoxPicked: id => view.focusBoxes(id)
            onArtboardClicked: view.endPick()
        }

        inspectorPane: TemplateInspector {
            id: inspector
            anchors.fill: parent
            editor: view.templateEditor
            regions: view.regions
            style: {
                if (!canvas.dragging)
                    return view.templateEditor.style
                const f = canvas.dragFrame
                return Object.assign({}, view.templateEditor.style, {frame: {x: f.x, y: f.y, w: f.width, h: f.height}})
            }
            refWidth: canvas.refWidth
            refHeight: canvas.refHeight
            aspectLocked: view.aspectLocked
            onAspectLockToggled: view.aspectLocked = !view.aspectLocked
            // The user opened another tab or the sample text, so Delete no longer means the box.
            onBeforeMutate: {
                view.commitPending()
                view.boxKeysTarget = ""
            }
            onBoxPicked: id => view.focusBoxes(id)
            onShowRequested: view.showRequested()
        }
    }
}
