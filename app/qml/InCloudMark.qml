pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Marks a file that is in iCloud and not on this Mac yet (#631). It isn't red or amber, because nothing is
// broken, and it goes away when the file arrives. Like SlideMacroBadge, it creates no items for other files
// and takes no clicks. On a tile with a MouseArea it goes above that.
Loader {
    id: mark

    property string mediaId: ""   // "" for a slide with no media
    property bool hasTooltip: true   // false on a tile whose own tooltip shows `message`
    // The media library already knows the answer, so this never touches the disk.
    readonly property string message: mediaId !== "" && MediaLibrary.inCloudRevision > 0 ? MediaLibrary.inCloudText(mediaId) : ""

    active: message !== ""
    visible: active

    sourceComponent: Rectangle {
        implicitWidth: 20
        implicitHeight: 16
        radius: Theme.radiusSm
        color: Theme.scrim
        border.width: 1
        border.color: Theme.borderDefault
        Accessible.role: Accessible.StaticText
        Accessible.name: mark.message

        VIcon {
            anchors.centerIn: parent
            name: "cloud"
            size: 11
            color: Theme.textPrimary
        }
        HoverHandler { id: hover }
        VTooltip {
            objectName: "inCloudToolTip"
            visible: mark.hasTooltip && hover.hovered
            text: mark.message
        }
    }
}
