pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// A library song on its way into the service list (#263): SongListPane drags it, ServicePane
// reads what to add from it.
Item {
    id: root

    property string songId: ""
    property string songTitle: ""

    Drag.keys: ["application/x-visualis-song"]

    Rectangle {
        anchors.fill: parent
        visible: root.Drag.active
        opacity: 0.92
        radius: Theme.radiusSm
        color: Theme.bgElevated
        border.width: 1.5
        border.color: Theme.accent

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
}
