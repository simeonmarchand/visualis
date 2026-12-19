pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The drag of a presentation tile into the service (#491).
LibraryDrag {
    id: root

    property string presentationId: ""
    property string presentationTitle: ""
    property url thumbnail: ""

    function addAt(at: int) {
        ServiceList.addStoredPresentation(ServiceList.openId, root.presentationId, at)
    }

    Image {
        anchors.fill: parent
        source: root.thumbnail
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        sourceSize.width: 320
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 22
        color: Theme.scrim

        Text {
            anchors.fill: parent
            anchors.leftMargin: Theme.xs + 2
            anchors.rightMargin: Theme.xs + 2
            verticalAlignment: Text.AlignVCenter
            text: root.presentationTitle
            font: Theme.fontCaption
            color: Theme.textPrimary
            elide: Text.ElideRight
        }
    }
}
