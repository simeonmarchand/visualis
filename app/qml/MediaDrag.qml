pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// A media tile dragged into the service (#99).
LibraryDrag {
    id: root

    property string assetId: ""
    property string mediaTitle: ""
    property url thumbnail: ""
    property string kind: ""
    property int place: -1   // the tile's place in the media pane, for a drop on another tile there

    function addAt(at: int) {
        ServiceList.addMedia(ServiceList.openId, root.assetId, root.mediaTitle, at)
    }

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
                textFormat: Text.PlainText
                font: Theme.fontCaption
                color: Theme.textPrimary
                elide: Text.ElideRight
                Layout.alignment: Qt.AlignVCenter
            }
        }
    }
}
