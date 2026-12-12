import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A song's row: in the library's list (SongListPane) and in the service's song picker (#341).
// Set `width` and `selected`. It doesn't take focus, so the keys stay where they were (#24).
ItemDelegate {
    id: row

    required property var modelData
    required property int index
    property bool selected: false
    // Drawn pressed. A child that takes the press itself, like SongListPane's SongDrag, sets it.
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
