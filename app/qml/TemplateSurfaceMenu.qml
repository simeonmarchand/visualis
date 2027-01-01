import QtQuick
import Visualis.Ui

// The right-click menu of a template where there is no box (#571), on the canvas and in the Objects list. A built-in
// template can't be changed, so its menu has only Duplicate Template and a disabled Paste Box that gives the reason.
VMenu {
    id: root

    required property TemplateEditor editor
    required property bool typing   // for PasteBoxItem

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
    PasteBoxItem {
        objectName: "pasteBoxItem"
        editor: root.editor
        typing: root.typing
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
