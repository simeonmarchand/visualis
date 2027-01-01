pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// One tile of a library grid (#97, #491). It has a 16:9 thumbnail over a caption and shows the
// details as a tooltip. As a row of a list (#575), it has a small thumbnail with the caption and the
// details beside it. Children, such as the tile's drag, cover the whole tile. `overlays`, such as a
// badge or a chip, cover only the thumbnail.
Item {
    id: tile

    property url thumbnail: ""
    property string caption: ""
    property string details: ""
    property string note: ""        // about the file's state, only for the tooltip
    property string clickHint: ""   // what a click does, if the tooltip should say so
    property bool asRow: false
    // The border's color when the tile is live or selected, and transparent otherwise.
    property color highlight: "transparent"
    property alias overlays: frame.data
    // The thumbnail's area, which sets the size of a drag's image.
    readonly property alias frame: frame
    readonly property int cardInset: Theme.xs + 2   // to just inside the card's border, for a MenuTarget's mark
    readonly property bool hovered: hover.hovered
    // The text that the tile doesn't show in full, followed by the note and the hint.
    readonly property string tooltip: [captionLabel.truncated ? caption : "",
                                       !asRow || detailsLabel.truncated ? details : "",
                                       note, clickHint].filter(t => t !== "").join("\n")

    // The row's layout. The tile's layout is below.
    states: State {
        when: tile.asRow
        PropertyChanges {
            card.anchors.topMargin: 1
            card.anchors.bottomMargin: 1
            frame.anchors.margins: 3
            frame.height: card.height - 6
            frame.width: Math.round(frame.height * 16 / 9)
            captionLabel.anchors.leftMargin: Theme.sm
            captionLabel.verticalAlignment: Text.AlignBottom
            captionLabel.color: Theme.textPrimary
        }
        AnchorChanges {
            target: frame
            anchors.right: undefined
        }
        AnchorChanges {
            target: captionLabel
            anchors.left: frame.right
            anchors.top: card.top
            anchors.bottom: card.verticalCenter
        }
    }

    Rectangle {
        id: card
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
            objectName: "libraryTileCaption"
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: frame.bottom
            anchors.bottom: parent.bottom
            anchors.leftMargin: Theme.xs + 2
            anchors.rightMargin: Theme.xs + 2
            verticalAlignment: Text.AlignVCenter
            text: tile.caption
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            font: Theme.fontCaption
            color: tile.hovered ? Theme.textPrimary : Theme.textSecondary
        }
        Label {
            id: detailsLabel
            objectName: "libraryTileDetails"
            visible: tile.asRow
            anchors.left: captionLabel.left
            anchors.right: captionLabel.right
            anchors.top: parent.verticalCenter
            text: tile.details
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font: Theme.fontCaption
            color: Theme.textSecondary
        }
    }

    VTooltip {
        objectName: "libraryTileTooltip"
        visible: tile.hovered && tile.tooltip !== ""
        text: tile.tooltip
    }
    HoverHandler { id: hover }
}
