pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// One slide in Show mode's list and text views (#410). The list view puts the slide's tile on the
// left as a thumbnail, and the tile shows the slide's label and marks it live or next. The text
// view has no tile. It shows a SlideHeaderRow above the slide's text, and the row's border marks it
// live or next.
Rectangle {
    id: row

    property slideContent content
    // The same properties as SlideTile's.
    property bool media: false
    property var background: ({})
    property string text
    property string groupLabel
    property string groupColor
    property int slideNumber: 0
    property bool groupStart: false
    property var slideLabel: ({})
    property string ownTime: ""
    property var macro: ({})
    property bool isCurrent: false
    property bool isNext: false
    // The first slide of the item the operator picked in the sidebar (#512).
    property bool isSelected: false
    property bool inSelection: false   // as SlideTile's
    property bool dimmed: false
    property bool thumbnail: false
    property int thumbnailWidth: 176

    signal clicked(int modifiers)
    signal rightClicked()

    readonly property bool blank: text.trim() === ""
    // The text a media slide's row shows in place of slide text: the media's kind, length, and trouble.
    readonly property string mediaText: [background.kind === "video" ? "Video" : background.kind === "image" ? "Image" : "",
                                         background.duration ?? "",
                                         background.trouble ?? ""].filter(part => part !== "").join(" · ")
    readonly property bool marked: !thumbnail && (isCurrent || isSelected || isNext)
    readonly property int textLeft: thumbnail ? Theme.sm + thumbnailWidth + Theme.md : Theme.md + 4

    // Computed from the parts' own heights, not from a Layout's. A Layout's heights settle only at
    // the next polish, after the list has already placed the row to show the live slide.
    implicitHeight: thumbnail ? tile.height + Theme.sm * 2 : body.y + body.height + Theme.sm
    radius: Theme.radiusMd
    color: mouseArea.pressed ? Theme.bgSurfacePressed
         : mouseArea.containsMouse ? Theme.bgSurfaceHover
         : Theme.bgPanel   // a shade darker than an item's header (#568)
    border.width: !marked ? 1 : isCurrent ? 3 : 2
    // Same order as SlideTile's border. Live wins over selected, and selected wins over next.
    border.color: !marked ? (mouseArea.containsMouse ? Theme.borderStrong : Theme.borderSubtle)
                : isCurrent ? (LiveMark.onScreen ? Theme.live : Theme.offScreen)
                : isSelected ? Theme.accent
                : Theme.next

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        // The thumbnail takes only left clicks, so this gets its right-clicks too.
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => mouse.button === Qt.RightButton ? row.rightClicked() : row.clicked(mouse.modifiers)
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
            objectName: "serviceListTile"
            width: row.thumbnailWidth
            content: row.content
            media: row.media
            background: row.background
            matte: row.color
            groupLabel: row.groupLabel
            groupColor: row.groupColor
            slideNumber: row.slideNumber
            groupStart: row.groupStart
            slideLabel: row.slideLabel
            ownTime: row.ownTime
            macro: row.macro
            isCurrent: row.isCurrent
            isNext: row.isNext
            isSelected: row.isSelected
            inSelection: row.inSelection
            dimmed: row.dimmed
            onClicked: modifiers => row.clicked(modifiers)
        }
    }

    Loader {
        id: label
        active: !row.thumbnail
        x: row.textLeft
        y: Theme.sm
        width: row.width - row.textLeft - Theme.sm
        height: 18
        sourceComponent: RowLayout {
            spacing: Theme.xs

            SlideHeaderRow {
                Layout.fillWidth: true
                Layout.fillHeight: true
                groupLabel: row.groupLabel
                groupColor: row.groupColor
                slideNumber: row.slideNumber
                groupStart: row.groupStart
                slideLabel: row.slideLabel
                isCurrent: row.isCurrent
                isNext: row.isNext
                inSelection: row.inSelection
            }

            // The list view's tile has its own badges.
            VBadge {
                objectName: "ownTimeBadge"
                visible: row.ownTime !== ""
                Layout.preferredHeight: 18
                monospace: true
                iconName: "clock"
                text: row.ownTime
            }
            SlideMacroBadge {
                objectName: "slideMacroBadge"
                visible: active
                filled: false
                macro: row.macro
            }
            InCloudMark {
                objectName: "inCloudMark"
                mediaId: row.background.id ?? ""
            }
            CutTextBadge {
                objectName: "cutTextBadge"
                visible: active
                content: row.content
            }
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
        opacity: row.dimmed ? Theme.disabledOpacity : 1
        color: row.media && (row.background.trouble ?? "") !== "" ? Theme.danger : row.blank ? Theme.textTertiary : Theme.textPrimary
        wrapMode: Text.Wrap
        elide: Text.ElideRight
    }
}
