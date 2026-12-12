import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// One song's row. SongListPane uses it for the library's list, and SongPicker uses it for the
// service's song picker (#341). Set `width` and `selected`. The row doesn't take focus, so key
// presses still go to the item that had focus (#24).
ItemDelegate {
    id: row

    required property var modelData
    required property int index
    property bool selected: false
    // When true, the row is drawn pressed. A child that handles the press itself sets it, such
    // as SongListPane's SongDrag.
    property bool pressedLook: down

    height: 31
    padding: 0
    hoverEnabled: true
    highlighted: selected
    focusPolicy: Qt.NoFocus

    contentItem: RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.md + 4
        anchors.rightMargin: Theme.md + 4
        spacing: Theme.sm

        VIcon {
            name: "music"
            size: 14
            color: row.selected ? Theme.accent : (row.hovered ? Theme.textSecondary : Theme.textTertiary)
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            Layout.fillWidth: true
            text: row.modelData.title
            font: row.selected ? Theme.fontBodyMedium : Theme.fontBody
            color: row.selected || row.hovered ? Theme.textPrimary : Theme.textSecondary
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
    }

    background: Item {
        VListRowBackground {
            anchors.fill: parent
            anchors.leftMargin: Theme.sm
            anchors.rightMargin: Theme.sm
            anchors.topMargin: 1
            anchors.bottomMargin: 1
            selected: row.selected
            down: row.pressedLook
            hovered: row.hovered
        }
    }
}
