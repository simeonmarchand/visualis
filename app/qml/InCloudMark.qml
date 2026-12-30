pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Marks a file that is in iCloud and not on this Mac yet (#631). It isn't red or amber, because nothing is
// broken. It disappears when the file arrives. Like SlideMacroBadge, it creates no items for other files
// and takes no clicks. On a tile with a MouseArea, place it above the MouseArea.
Loader {
    id: mark

    property string mediaId: ""   // "" for a slide with no media
    property bool hasTooltip: true   // false on a tile whose own tooltip shows `message`
    // The media library already has the answer in memory, so this never accesses the disk.
    readonly property string message: mediaId !== "" && MediaLibrary.inCloudRevision > 0 ? MediaLibrary.inCloudText(mediaId) : ""

    active: message !== ""
    visible: active

    sourceComponent: IconChip {
        iconName: "cloud"
        iconSize: 11
        Accessible.role: Accessible.StaticText
        Accessible.name: mark.message

        HoverHandler { id: hover }
        VTooltip {
            objectName: "inCloudToolTip"
            visible: mark.hasTooltip && hover.hovered
            text: mark.message
        }
    }
}
