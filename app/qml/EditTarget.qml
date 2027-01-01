import QtQuick

// What the Edit menu's Cut, Copy, Paste and Duplicate act on while the user isn't typing. This is the picked slide
// (PickedSlide) or, in Theme mode, the picked box or the template (PickedBox). It says which of the four can run now
// and what the menu calls them.
QtObject {
    property bool canCut: false
    property bool canCopy: false
    property bool canPaste: false
    property bool canDuplicate: false
    property string cutText: "Cut"
    property string copyText: "Copy"
    property string pasteText: "Paste"
    property string duplicateText: "Duplicate"

    signal commandRequested(string command)   // "cut", "copy", "paste" or "duplicate"
}
