pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// A media tile on its way into the service list (#99): MediaPane drags it, ServicePane reads
// what to add from it.
Item {
    id: root

    property string assetId: ""
    property string mediaTitle: ""
    property url thumbnail: ""
    property string kind: ""

    Drag.keys: ["application/x-visualis-media"]

    Rectangle {
        anchors.fill: parent
        visible: root.Drag.active
        opacity: 0.92
        radius: Theme.radiusSm
        color: Theme.bgElevated
        border.width: 1.5
        border.color: Theme.accent
        clip: true

        Image {
            anchors.fill: parent
            source: root.thumbnail
            fillMode: Image.PreserveAspectCrop
            asynchronous: true
            sourceSize.width: 320
        }

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: 22
            color: Theme.scrim

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.xs + 2
                anchors.rightMargin: Theme.xs + 2
                spacing: Theme.xs

                VIcon {
                    visible: root.kind === "video"
                    name: "video"
                    size: 12
                    color: Theme.textPrimary
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    Layout.fillWidth: true
                    text: root.mediaTitle
                    font: Theme.fontCaption
                    color: Theme.textPrimary
                    elide: Text.ElideRight
                    Layout.alignment: Qt.AlignVCenter
                }
            }
        }
    }
}
