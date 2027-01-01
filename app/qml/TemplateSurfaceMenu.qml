import QtQuick
import Visualis.Ui

// The right-click menu of a template where there is no box (#571), on the canvas and in the Objects list. A built-in
// template can't be changed, so its menu has only Duplicate Template, and Paste Box with the reason it's off.
VMenu {
    id: root

    required property TemplateEditor editor
    // Whether text is being typed, which Paste's key is then for. The open menu has the focus, so it's read as it opens.
    required property bool typing
    property bool _wasTyping: false
    onAboutToShow: _wasTyping = typing

    signal boxAddRequested(string source)
    signal boxPasteRequested()
    signal backgroundRequested()
    signal duplicateRequested()

    readonly property bool editable: !editor.builtIn
    readonly property bool stageKind: editor.kind === "stage"
    // A lower third is drawn over the live background (#535).
    readonly property bool hasBackground: editable && editor.kind !== "lower_third"

    VMenuItem {
        objectName: "addTextBoxItem"
        text: "Add Text Box"
        offered: root.editable && !root.stageKind
        onTriggered: root.boxAddRequested("fixed_text")
    }
    AddBoxMenu {
        objectName: "surfaceAddBoxMenu"
        editor: root.editor
        offered: root.editable && root.stageKind
        onChosen: source => root.boxAddRequested(source)
    }
    VMenuItem {
        objectName: "pasteBoxItem"
        text: "Paste Box"
        shortcutText: root._wasTyping ? "" : "\u2318V"
        enabled: toolTip === ""
        toolTip: root.editor.pasteRefusal
        onTriggered: root.boxPasteRequested()
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "templateBackgroundItem"
        text: "Background…"
        offered: root.hasBackground
        onTriggered: root.backgroundRequested()
    }
    VMenuItem {
        objectName: "clearTemplateBackgroundItem"
        text: "Clear Background"
        offered: root.hasBackground && !root.stageKind   // a stage template always has a color
        enabled: root.editor.backgroundId !== ""
        onTriggered: root.editor.setBackgroundId("")
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "duplicateTemplateItem"
        text: "Duplicate Template"
        onTriggered: root.duplicateRequested()
    }
}
