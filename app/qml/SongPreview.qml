pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The song's slides through its template, in play order. Edit selects slides here to style
// them (#95; Command or Shift for more); Reflow only shows them, with the one its text cursor
// is on picked (currentKey, #185).
GridView {
    id: preview
    objectName: "editorPreview"

    required property SongEditor session
    property bool selectable: false
    property string currentKey
    property var slides: session.previewSlides

    clip: true
    boundsBehavior: Flickable.StopAtBounds
    model: slides
    currentIndex: slides.findIndex(s => s.key === currentKey)
    onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, GridView.Contain)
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
        isSelected: preview.selectable ? preview.session.selectedKeys.includes(modelData.key)
                                       : modelData.key === preview.currentKey
        overrideCount: modelData.overrides
        onClicked: modifiers => {
            if (preview.selectable)
                preview.session.selectSlide(modelData.key, (modifiers & (Qt.ControlModifier | Qt.MetaModifier | Qt.ShiftModifier)) !== 0)
        }
    }
}
