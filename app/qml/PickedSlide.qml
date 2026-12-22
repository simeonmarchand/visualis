import QtQuick
import Visualis.Ui

// The slide that the Edit menu's Cut, Copy, Paste and Duplicate act on (#558), and which of them can
// run now. The Delete key would delete the same slide (#557). None of them may change what's on air.
QtObject {
    id: picked

    // Edit's song session, which also has the slide clipboard.
    required property SongEditor session
    // Whether the operator window accepts these commands now.
    property bool active: true

    readonly property slidePick _pick: SlidePicks.read(DeleteKey.picked)
    readonly property bool inEdit: _pick.inEdit
    readonly property string songId: inEdit ? session.songId : _pick.songId
    // Edit allows several slides to be selected. No slide is the picked one then.
    readonly property string slideKey: !inEdit || (session.selectedKeys.length === 1
                                                   && session.selectedKeys[0] === _pick.slideKey) ? _pick.slideKey : ""

    readonly property bool canCopy: active && slideKey !== ""
    readonly property bool canCut: canCopy && AirGuard.allows("cut", songId, slideKey)
    readonly property bool canDuplicate: canCopy && AirGuard.allows("duplicate", songId, slideKey)
    readonly property bool canPaste: canCopy && AirGuard.allows("paste", songId, slideKey) && session.hasCopiedSlide
}
