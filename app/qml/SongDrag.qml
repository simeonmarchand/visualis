pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// A library song dragged into the service (#263).
LibraryDrag {
    id: root

    property string songId: ""
    property string songTitle: ""

    function addAt(at: int): bool {
        return ServiceList.addSong(root.songId, at)
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.sm
        anchors.rightMargin: Theme.sm
        spacing: Theme.sm

        VIcon {
            name: "music"
            size: 14
            color: Theme.accent
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            Layout.fillWidth: true
            text: root.songTitle
            font: Theme.fontBody
            color: Theme.textPrimary
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }
    }
}
