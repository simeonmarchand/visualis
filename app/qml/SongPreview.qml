pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// Reflow's preview: slides through the song's template, with the one its text cursor is on
// (currentKey, #185) picked and scrolled into view. It only shows; nothing here goes live.
GridView {
    id: preview
    objectName: "songPreview"

    required property var slides
    property string currentKey
    // The live slide's key, or "". Its tile is marked as in Show (#578).
    property string liveKey
    // Not currentIndex: the view resets that itself when the model changes.
    readonly property int pickedIndex: slides.findIndex(s => s.key === currentKey)

    function showPicked() {
        if (pickedIndex >= 0)
            positionViewAtIndex(pickedIndex, GridView.Contain)
    }

    clip: true
    boundsBehavior: Flickable.StopAtBounds
    model: slides
    onPickedIndexChanged: showPicked()
    // Each save makes a new model, and a new model scrolls the view back to the top: scroll
    // once it has. Laid out again (first shown, resized), the picked tile moves too.
    onModelChanged: Qt.callLater(showPicked)
    onHeightChanged: Qt.callLater(showPicked)
    readonly property int columns: Math.max(1, Math.floor(width / 200))
    cellWidth: Math.floor(width / columns)
    cellHeight: Math.round((cellWidth - Theme.sm) * 9 / 16) + 34
    ScrollBar.vertical: VScrollBar {}

    delegate: SlideTile {
        required property var modelData
        required property int index
        objectName: "previewTile" + index
        width: preview.cellWidth - Theme.sm
        slideNumber: index + 1
        content: modelData.content
        groupLabel: modelData.groupLabel
        groupColor: modelData.groupColor
        isSelected: modelData.key === preview.currentKey
        isCurrent: preview.liveKey !== "" && modelData.key === preview.liveKey
        overrideCount: modelData.overrides
    }
}
