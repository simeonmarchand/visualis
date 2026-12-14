pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// One slide in Show mode's list and text views (#410). The list view puts the slide's tile on
// the left as a thumbnail; the text view has none and names the slide's number and group above
// its text. Borders mark the live and next slides as SlideTile's do.
Rectangle {
    id: row

    property slideContent content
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
    readonly property int textLeft: thumbnail ? Theme.sm + thumbnailWidth + Theme.md : Theme.md + 4

    // From the parts' own heights, not a Layout's: those settle only at the next polish, after
    // the list has already placed the row to show the live slide.
    implicitHeight: thumbnail ? tile.height + Theme.sm * 2 : body.y + body.height + Theme.sm
    radius: Theme.radiusMd
    color: mouseArea.pressed ? Theme.bgSurfacePressed
         : mouseArea.containsMouse ? Theme.bgSurfaceHover
         : Theme.bgSurface
    border.width: isCurrent ? 3 : isNext ? 2 : 1
    border.color: isCurrent ? Theme.live
                : isNext ? Theme.next
                : mouseArea.containsMouse ? Theme.borderStrong
                : Theme.borderSubtle

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: row.clicked()
    }

    // The text view's group accent, where the list view has the tile's.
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

    SlideTile {
        id: tile
        visible: row.thumbnail
        x: Theme.sm
        y: Theme.sm
        width: row.thumbnailWidth
        content: row.content
        groupLabel: row.groupLabel
        groupColor: row.groupColor
        slideNumber: row.slideNumber
        groupStart: row.groupStart
        isCurrent: row.isCurrent
        isNext: row.isNext
        onClicked: row.clicked()
    }

    // The tile names the slide in the list view; the text view names it here.
    RowLayout {
        id: label
        visible: !row.thumbnail
        x: row.textLeft
        y: Theme.sm
        width: row.width - row.textLeft - Theme.sm
        height: row.thumbnail ? 0 : 18
        spacing: Theme.xs + 2

        Text {
            text: String(row.slideNumber)
            font: Theme.fontMonoCaption
            color: Theme.textTertiary
        }

        Text {
            Layout.fillWidth: true
            text: row.groupLabel
            font: Theme.fontCaption
            color: Theme.textSecondary
            elide: Text.ElideRight
        }

        VBadge {
            visible: row.isCurrent
            Layout.preferredHeight: 18
            tone: "live"
            filled: true
            text: "LIVE"
        }

        VBadge {
            visible: !row.isCurrent && row.isNext
            Layout.preferredHeight: 18
            tone: "next"
            text: "NEXT"
        }
    }

    Text {
        id: body
        x: row.textLeft
        y: row.thumbnail ? Theme.sm : label.y + label.height + Theme.xs
        width: row.width - row.textLeft - Theme.sm
        // The list view keeps each row as tall as its thumbnail.
        height: row.thumbnail ? Math.min(implicitHeight, tile.height) : implicitHeight
        text: row.blank ? (row.content.image.toString() !== "" ? "Image" : "Blank") : row.text
        font: Theme.fontBody
        color: row.blank ? Theme.textTertiary : Theme.textPrimary
        wrapMode: Text.Wrap
        elide: Text.ElideRight
    }
}
