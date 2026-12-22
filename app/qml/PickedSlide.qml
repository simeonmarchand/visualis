import QtQuick
import Visualis.Ui

// The slide that the Edit menu's Cut, Copy, Paste and Duplicate act on (#558), and which of them can
// run now. It's the one the Delete key would delete (#557). None of them may change what's on air.
QtObject {
    id: picked

    // Edit's song session, which also has the slide clipboard.
    required property SongEditor session
    // Whether the operator window takes these commands now.
    property bool active: true

    // The pick is "slide:<slide key>" in Edit and "showSlide:<song id>|<slide key>" in Show.
    readonly property list<string> _pick: DeleteKey.picked.split(/[:|]/)
    // In Edit, several slides can be selected, and then none of them is the picked one.
    readonly property bool _inEdit: _pick[0] === "slide" && session.selectedKeys.length === 1
                                    && session.selectedKeys[0] === _pick[1]
    readonly property string songId: _inEdit ? session.songId : _pick[0] === "showSlide" ? _pick[1] : ""
    readonly property string slideKey: _inEdit ? _pick[1] : _pick[0] === "showSlide" ? _pick[2] : ""

    readonly property bool canCopy: active && slideKey !== ""
    // Reading LiveState.slideKey first makes these follow LiveState's changes, as in ShowSlideMenu.
    readonly property bool canCut: canCopy
        && !(LiveState.slideKey !== "" && LiveState.removingChangesAir(songId, slideKey))
    readonly property bool canDuplicate: canCopy
        && !(LiveState.slideKey !== "" && LiveState.insertingAfterChangesAir(songId, slideKey))
    readonly property bool canPaste: canDuplicate && session.hasCopiedSlide
}
