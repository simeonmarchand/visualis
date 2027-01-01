import QtQuick
import Visualis.Ui

// The right-click menu of a template's box (#571), on the canvas and in the Objects list. The box needn't be the
// selected one, so each item that acts on the box selects it first. A built-in template can't be changed, so its boxes can
// only be copied. Its menu still has Cut, Paste and Duplicate (#642), and their tooltips say why they're disabled.
VMenu {
    id: root

    required property TemplateEditor editor
    required property var regions   // editor.regions, read once per change
    property string boxId: ""
    // Whether Delete and Cut's key act on the selected box, and whether the keys of Copy and Duplicate do. The open menu
    // has the focus, so these are read as the menu opens.
    required property bool cutKeyMeansBox
    required property bool copyKeyMeansBox
    property bool _cutKeyMeantBox: false
    property bool _copyKeyMeantBox: false
    required property bool typing
    readonly property bool cutKeyActsHere: _cutKeyMeantBox && boxId === editor.regionId
    readonly property bool copyKeyActsHere: _copyKeyMeantBox && boxId === editor.regionId

    signal boxPicked(string boxId)   // comes before the item's action
    signal renameRequested(string boxId)
    signal removeRequested()
    signal commandRequested(string command)   // "cut", "copy", "paste" or "duplicate"

    readonly property int place: regions.findIndex(r => r.id === boxId)
    readonly property var box: regions[place] ?? ({})
    readonly property bool editable: !editor.builtIn

    function forBox(id: string): VMenu {
        boxId = id
        return root
    }

    onAboutToShow: {
        _cutKeyMeantBox = cutKeyMeansBox
        _copyKeyMeantBox = copyKeyMeansBox
    }

    // The box can be gone by now, and the action would then change the box that stays selected.
    function act(action: var) {
        root.boxPicked(root.boxId)
        if (root.editor.regionId === root.boxId)
            action()
    }

    VMenuItem {
        objectName: "renameBox"
        text: "Rename…"
        offered: root.editable
        onTriggered: root.act(() => root.renameRequested(root.boxId))
    }
    VMenuItem {
        objectName: "toggleBoxHidden"
        text: root.box.hidden ? "Show on the Stage" : "Hide on the Stage"
        offered: root.editable && root.editor.kind === "stage"
        onTriggered: {
            const hides = !root.box.hidden
            root.act(() => { root.editor.regionHidden = hides })
        }
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "bringBoxToFront"
        text: "Bring to Front"
        offered: root.editable
        enabled: root.place < root.regions.length - 1
        onTriggered: root.act(() => root.editor.bringRegionToFront())
    }
    VMenuItem {
        objectName: "bringBoxForward"
        text: "Bring Forward"
        offered: root.editable
        enabled: root.place < root.regions.length - 1
        onTriggered: root.act(() => root.editor.moveRegion(1))
    }
    VMenuItem {
        objectName: "sendBoxBackward"
        text: "Send Backward"
        offered: root.editable
        enabled: root.place > 0
        onTriggered: root.act(() => root.editor.moveRegion(-1))
    }
    VMenuItem {
        objectName: "sendBoxToBack"
        text: "Send to Back"
        offered: root.editable
        enabled: root.place > 0
        onTriggered: root.act(() => root.editor.sendRegionToBack())
    }
    AlignMenu {
        objectName: "templateBoxAlignMenu"
        offered: root.editable
        onChosen: edge => root.act(() => root.editor.alignFrame(edge))
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "cutBox"
        text: "Cut Box"
        shortcutText: root.cutKeyActsHere ? "\u2318X" : ""
        enabled: toolTip === ""
        toolTip: root.box.removeRefusal ?? ""
        onTriggered: root.act(() => root.commandRequested("cut"))
    }
    VMenuItem {
        objectName: "copyBox"
        text: "Copy Box"
        shortcutText: root.copyKeyActsHere ? "\u2318C" : ""
        onTriggered: root.act(() => root.commandRequested("copy"))
    }
    PasteBoxItem {
        objectName: "pasteBox"
        editor: root.editor
        typing: root.typing
        onTriggered: root.commandRequested("paste")
    }
    VMenuItem {
        objectName: "duplicateBox"
        text: "Duplicate Box"
        shortcutText: root.copyKeyActsHere ? "\u2318D" : ""
        enabled: toolTip === ""
        toolTip: root.box.duplicateRefusal ?? ""
        onTriggered: root.act(() => root.commandRequested("duplicate"))
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "copyTemplateBoxStyle"
        text: "Copy Text Style"
        onTriggered: root.act(() => root.editor.copyStyle())
    }
    VMenuItem {
        objectName: "pasteTemplateBoxStyle"
        text: "Paste Text Style"
        offered: root.editable
        enabled: root.editor.hasCopiedStyle
        onTriggered: root.act(() => root.editor.pasteStyle())
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "deleteBox"
        text: "Delete Box"
        shortcutText: root.cutKeyActsHere ? "\u232B" : ""
        offered: root.editable
        enabled: toolTip === ""
        toolTip: root.box.removeRefusal ?? ""
        onTriggered: root.act(() => root.removeRequested())
    }
}
