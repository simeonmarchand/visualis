pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Warns that the audience output cuts off some of a slide's text (#583), and names it in a tooltip.
// Nothing is built, and it has no size, until something is cut. It takes no clicks, so a click on it is a
// click on the slide. Put it above the slide's MouseArea, or that keeps the hover to itself.
Loader {
    id: badge

    property slideContent content
    readonly property string message: CutText.revision >= 0 ? CutText.messageFor(badge.content) : ""

    active: message !== ""

    sourceComponent: VBadge {
        id: mark
        implicitWidth: 24
        implicitHeight: 18
        tone: "warning"
        filled: true
        Accessible.role: Accessible.StaticText
        Accessible.name: badge.message

        VIcon {
            anchors.centerIn: parent
            name: "alert-triangle"
            size: 12
            color: mark.foregroundColor
        }

        HoverHandler { id: hover }
        VTooltip {
            objectName: "cutTextToolTip"
            visible: hover.hovered
            text: badge.message
        }
    }
}
