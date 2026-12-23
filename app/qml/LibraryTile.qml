pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// One tile of a library grid (#97, #491). It has a 16:9 thumbnail over a caption and shows the
// details as a tooltip. As a row of a list (#575), it has a small thumbnail with the caption and the
// details beside it. Children, such as the tile's drag, cover the whole tile. `overlays`, such as a
// badge or a chip, cover the thumbnail.
Item {
    id: tile

    property url thumbnail: ""
    property string caption: ""
    property string details: ""
    property bool asRow: false
    // The border's color when the tile is live or selected, and transparent otherwise.
    property color highlight: "transparent"
    property alias overlays: frame.data
    // The thumbnail's area, which sets the size of a drag's image.
    readonly property alias frame: frame
    readonly property bool hovered: hover.hovered
    // What the tile doesn't show in full.
    readonly property string tooltip: [captionLabel.truncated ? caption : "",
                                       !asRow || detailsLabel.truncated ? details : ""].filter(t => t !== "").join("\n")

    Rectangle {
        id: card
        readonly property int inset: tile.asRow ? 3 : 0   // around the thumbnail
        readonly property int textX: tile.asRow ? frame.x + frame.width + Theme.sm : Theme.xs + 2
        anchors.fill: parent
        anchors.leftMargin: Theme.xs
        anchors.rightMargin: Theme.xs
        anchors.topMargin: tile.asRow ? 1 : Theme.xs
        anchors.bottomMargin: tile.asRow ? 1 : Theme.xs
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
            x: card.inset
            y: card.inset
            width: tile.asRow ? Math.round(height * 16 / 9) : parent.width
            height: tile.asRow ? parent.height - 2 * card.inset : Math.round(width * 9 / 16)
            color: Theme.canvasBlack

            Image {
                objectName: "libraryTilePicture"
                anchors.fill: parent
                source: tile.thumbnail
                fillMode: Image.PreserveAspectFit
                asynchronous: true   // decoding a thumbnail never holds up the window
                sourceSize.width: 320   // the same at every size, so a resize doesn't decode it again
            }
        }

        Label {
            id: captionLabel
            x: card.textX
            y: tile.asRow ? 0 : frame.height
            width: parent.width - x - Theme.xs - 2
            height: !tile.asRow ? parent.height - y : tile.details === "" ? parent.height : parent.height / 2
            verticalAlignment: tile.asRow && tile.details !== "" ? Text.AlignBottom : Text.AlignVCenter
            text: tile.caption
            elide: Text.ElideMiddle
            font: Theme.fontCaption
            color: tile.asRow || tile.hovered ? Theme.textPrimary : Theme.textSecondary
        }
        Label {
            id: detailsLabel
            objectName: "libraryTileDetails"
            visible: tile.asRow
            x: card.textX
            y: parent.height / 2
            width: captionLabel.width
            height: parent.height / 2
            verticalAlignment: Text.AlignTop
            text: tile.details
            elide: Text.ElideRight
            font: Theme.fontCaption
            color: Theme.textSecondary
        }
    }

    VTooltip {
        visible: tile.hovered && tile.tooltip !== ""
        text: tile.tooltip
        maxTextWidth: 320
    }
    HoverHandler { id: hover }
}
