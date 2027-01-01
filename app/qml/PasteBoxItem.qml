import QtQuick
import Visualis.Ui

// Paste Box in Theme mode's right-click menus (#642). While it's dimmed, its tooltip says why the copied box can't go in
// this template.
VMenuItem {
    id: item

    required property TemplateEditor editor
    // Whether text is being typed. The key is then for the text, so the item doesn't show it. An open menu has the focus,
    // so this is read as the menu opens.
    required property bool typing
    property bool _wasTyping: false

    text: "Paste Box"
    shortcutText: _wasTyping ? "" : "\u2318V"
    enabled: toolTip === ""
    toolTip: editor.pasteRefusal

    readonly property Connections _opening: Connections {
        target: item.menu
        function onAboutToShow() { item._wasTyping = item.typing }
    }
}
