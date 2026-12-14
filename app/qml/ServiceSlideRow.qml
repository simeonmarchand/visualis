pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// One slide in Show mode's list and text views (#410). The list view puts the slide's tile on the
// left as a thumbnail, and the tile shows the slide's label and marks it live or next. The text
// view has no tile. A SlideLabelRow shows the slide's label above its text, and the row's border
// marks it live or next.
Rectangle {
    id: row

    property slideContent content
    // Passed to the list view's tile (SlideTile has their meanings).
    property string backgroundId
    property url backgroundStill
    property string backgroundTrouble
    property bool media: false
    property bool video: false
    property string duration
    property string text
    property string groupLabel
    property string groupColor
    property int slideNumber: 0
    property bool groupStart: false
    property bool isCurrent: false
    property bool isNext: false
    property bool thumbnail: false
    property int thumbnailWidth: 176

    signal clicked()

    readonly property bool blank: text.trim() === ""
    // What a media slide's row says in place of text: its kind, its length, and its trouble.
    readonly property string mediaText: [video ? "Video" : "Image", duration,
                                         backgroundTrouble === "damaged" ? "Damaged"
                                         : backgroundTrouble !== "" ? "Missing" : ""].filter(part => part !== "").join(" · ")
    readonly property bool marked: !thumbnail && (isCurrent || isNext)
    readonly property int textLeft: thumbnail ? Theme.sm + thumbnailWidth + Theme.md : Theme.md + 4

    // Computed from the parts' own heights, not from a Layout's. A Layout's heights settle only at
    // the next polish, after the list has already placed the row to show the live slide.
    implicitHeight: thumbnail ? tile.height + Theme.sm * 2 : body.y + body.height + Theme.sm
    radius: Theme.radiusMd
    color: mouseArea.pressed ? Theme.bgSurfacePressed
         : mouseArea.containsMouse ? Theme.bgSurfaceHover
         : Theme.bgSurface
    border.width: !marked ? 1 : isCurrent ? 3 : 2
    border.color: marked ? (isCurrent ? Theme.live : Theme.next)
                : mouseArea.containsMouse ? Theme.borderStrong
                : Theme.borderSubtle

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: row.clicked()
    }

    // The text view's group accent. The list view uses the tile's accent instead.
    Rectangle {
        visible: !row.thumbnail
        x: row.border.width
        y: row.border.width
        width: 4
        height: row.height - row.border.width * 2
        topLeftRadius: Theme.radiusMd - row.border.width
        bottomLeftRadius: Theme.radiusMd - row.border.width
        color: Theme.groupFill(row.groupColor)
    }

    Loader {
        id: tile
        active: row.thumbnail
        x: Theme.sm
        y: Theme.sm
        sourceComponent: SlideTile {
            width: row.thumbnailWidth
            content: row.content
            backgroundId: row.backgroundId
            backgroundStill: row.backgroundStill
            backgroundTrouble: row.backgroundTrouble
            media: row.media
            video: row.video
            duration: row.duration
            groupLabel: row.groupLabel
            groupColor: row.groupColor
            slideNumber: row.slideNumber
            groupStart: row.groupStart
            isCurrent: row.isCurrent
            isNext: row.isNext
            onClicked: row.clicked()
        }
    }

    Loader {
        id: label
        active: !row.thumbnail
        x: row.textLeft
        y: Theme.sm
        width: row.width - row.textLeft - Theme.sm
        height: 18
        sourceComponent: SlideLabelRow {
            groupLabel: row.groupLabel
            groupColor: row.groupColor
            slideNumber: row.slideNumber
            groupStart: row.groupStart
            isCurrent: row.isCurrent
            isNext: row.isNext
        }
    }

    Text {
        id: body
        objectName: "rowText"
        x: row.textLeft
        y: row.thumbnail ? Theme.sm : label.y + label.height + Theme.xs
        width: row.width - row.textLeft - Theme.sm
        // The list view keeps each row as tall as its thumbnail.
        height: row.thumbnail ? Math.min(implicitHeight, tile.height) : implicitHeight
        text: row.media ? row.mediaText
            : row.blank ? (row.content.image.toString() !== "" ? "Image" : "Blank") : row.text
        font: Theme.fontBody
        color: row.media && row.backgroundTrouble !== "" ? Theme.danger : row.blank ? Theme.textTertiary : Theme.textPrimary
        wrapMode: Text.Wrap
        elide: Text.ElideRight
    }
}
