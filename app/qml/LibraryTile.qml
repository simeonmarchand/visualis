pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// One tile of a library grid (#97, #491). It has a 16:9 thumbnail over a caption and shows the
// details as a tooltip. Children, such as the tile's drag, cover the whole tile. `overlays`,
// such as a badge or a chip, cover the thumbnail.
Item {
    id: tile

    property url thumbnail: ""
    property string caption: ""
    property string details: ""
    // The border's color when the tile is live or selected, and transparent otherwise.
    property color highlight: "transparent"
    property alias overlays: frame.data
    // The thumbnail's area, which sets the size of a drag's image.
    readonly property alias frame: frame
    readonly property bool hovered: hover.hovered

    Rectangle {
        anchors.fill: parent
        anchors.margins: Theme.xs
        radius: Theme.radiusSm
        color: tile.hovered ? Theme.bgSurfaceHover : Theme.bgSurface
        border.width: tile.highlight.a > 0 ? 2 : 1
        border.color: tile.highlight.a > 0 ? tile.highlight
                    : tile.hovered ? Theme.borderStrong : Theme.borderSubtle
        clip: true

        Behavior on border.color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }

        Rectangle {
            id: frame
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: Math.round(width * 9 / 16)
            color: Theme.canvasBlack

            Image {
                anchors.fill: parent
                source: tile.thumbnail
                fillMode: Image.PreserveAspectFit
                asynchronous: true   // decoding a thumbnail never holds up the window
                sourceSize.width: 320
            }
        }

        Label {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: frame.bottom
            anchors.bottom: parent.bottom
            anchors.leftMargin: Theme.xs + 2
            anchors.rightMargin: Theme.xs + 2
            verticalAlignment: Text.AlignVCenter
            text: tile.caption
            elide: Text.ElideMiddle
            font: Theme.fontCaption
            color: tile.hovered ? Theme.textPrimary : Theme.textSecondary
        }
    }

    VTooltip {
        visible: tile.hovered && tile.details !== ""
        text: tile.details
    }
    HoverHandler { id: hover }
}
