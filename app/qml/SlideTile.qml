pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// One slide in the grid: top group color accent bar, compact label header with slide index
// and live and next status badges, and a 16:9 preview drawn the way the audience output draws
// the slide. The preview shows the slide's background as a still thumbnail (#407).
Item {
    id: tile

    property slideContent content
    // True for a media item's slide, which has no text.
    property bool media: false
    // The background the slide shows, as the {id, color, asset, trouble, kind, duration} map from
    // ServiceList.slidesFor. It is {} when the slide has no background.
    property var background: ({})
    // The color behind the tile, which its rounded corners show.
    property color matte: Theme.bgPanel
    readonly property var backgroundAsset: background.asset ?? {}
    readonly property bool hasStill: (backgroundAsset.thumbnail ?? "").toString() !== ""
    readonly property string backgroundColor: background.color ?? ""
    readonly property string backgroundTrouble: background.trouble ?? ""
    readonly property string duration: background.duration ?? ""
    property string groupLabel
    property string groupColor
    property var slideLabel: ({})   // see SlideHeaderRow
    // The slide's own time, if it has one in its item's slide timer (#602), such as "0:20".
    property string ownTime: ""
    property var macro: ({})   // see SlideMacroBadge
    property bool isCurrent: false
    property bool isNext: false
    // In the song editor (#95): picked for styling, and how many template properties it overrides.
    // In Show mode, the first slide of the item picked in the sidebar (#512).
    property bool isSelected: false
    // See SlideHeaderRow. The live border hides the selection border, so the label bar shows the selection too.
    property bool inSelection: false
    property int overrideCount: 0
    // Optional 1-based slide index shown in the label bar when > 0.
    property int slideNumber: 0
    // Whether this tile shows its group's hot key. See SlideHeaderRow.
    property bool groupStart: false
    // In Show mode, a disabled slide's preview is dimmed (#533).
    property bool dimmed: false
    readonly property string hotKey: labelRow.hotKey
    // True when this media tile's video is the background on screen, playing or paused on a frame.
    readonly property bool videoShowing: background.kind === "video" && LiveState.backgroundId === background.id
                                         && !LiveState.backgroundCleared

    // A drag over the tile would land on this tile if dropped (#513).
    property bool dropHighlighted: false

    signal clicked(int modifiers)
    // Only while rightClickable, so a right-click elsewhere still reaches the item under the tile.
    signal rightClicked()
    property bool rightClickable: false

    readonly property color accentColor: Theme.groupFill(groupColor)
    readonly property bool onScreen: isCurrent && LiveMark.onScreen
    // The live border is thicker. It is orange while the audience sees the slide and grey while they don't (#577).
    // The next border is teal and the selection border is blue, so no two states look alike.
    readonly property int borderWidth: tile.isCurrent ? 3 : (tile.isSelected || tile.isNext || tile.dropHighlighted) ? 2 : 1
    readonly property color borderColor: tile.dropHighlighted ? Theme.accent
                                        : tile.isCurrent ? (tile.onScreen ? Theme.live : Theme.offScreen)
                                        : tile.isSelected ? Theme.accent
                                        : tile.isNext ? Theme.next
                                        : tile.idleBorderColor
    // Only the hover color fades. A state's color shows at once.
    property color idleBorderColor: mouseArea.containsMouse ? Theme.borderStrong : Theme.borderSubtle
    Behavior on idleBorderColor {
        ColorAnimation {
            duration: Theme.durationFast
            easing.type: Theme.easingType
        }
    }
    // Constant 28px header (accent + label bar) fits cleanly in SongPreview's cellHeight (+34).
    readonly property int headerHeight: 28

    height: headerHeight + preview.height

    Rectangle {
        id: card
        anchors.fill: parent
        radius: Theme.radiusMd
        color: mouseArea.pressed ? Theme.bgSurfacePressed
             : mouseArea.containsMouse ? Theme.bgSurfaceHover
             : Theme.bgSurface

        Behavior on color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }

        // Top group color accent strip: 3px remains cleanly visible inside 1px or 2px borders.
        Item {
            id: accentBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 3 + tile.borderWidth
            clip: true

            Rectangle {
                width: parent.width
                height: Theme.radiusMd * 2
                radius: Theme.radiusMd
                color: tile.accentColor
            }
        }

        // The header bar, with the slide number, group label, slide label, and LIVE or NEXT badge.
        Item {
            id: labelBar
            anchors.top: accentBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: tile.headerHeight - accentBar.height

            Rectangle {
                anchors.fill: parent
                visible: tile.inSelection
                color: Theme.accentMuted
            }

            SlideHeaderRow {
                id: labelRow
                anchors.fill: parent
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm - 2
                groupLabel: tile.groupLabel
                groupColor: tile.groupColor
                slideNumber: tile.slideNumber
                groupStart: tile.groupStart
                slideLabel: tile.slideLabel
                isCurrent: tile.isCurrent
                isNext: tile.isNext
                inSelection: tile.inSelection
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.borderSubtle
            }
        }

        // Aspect-ratio locked 16:9 canvas matte hosting the audience lyrics preview.
        Rectangle {
            id: preview
            anchors.top: labelBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: Math.round(width * 9 / 16)
            color: Theme.canvasBlack
            topLeftRadius: 0
            topRightRadius: 0
            bottomLeftRadius: Theme.radiusMd
            bottomRightRadius: Theme.radiusMd
            clip: true
            opacity: tile.dimmed ? Theme.disabledOpacity : 1

            SlideImage {
                id: picture
                anchors.fill: parent
                content: tile.content
                backgroundAsset: tile.backgroundAsset
                backgroundColor: tile.backgroundColor
                // The tile is always 16:9. A lower third can be on the livestream alone (#387).
                outputAspect: OutputController.aspects[tile.content.showsOnMain ? "audience" : "livestream"]
                backdrop: false   // the preview's own black has the tile's rounded corners
            }

            // The output doesn't show a background whose file is missing or damaged.
            Rectangle {
                anchors.fill: parent
                visible: tile.backgroundTrouble !== ""
                color: Qt.rgba(0, 0, 0, 0.55)
            }

            // Rounds the picture's and the scrim's bottom corners to the tile's, without
            // MultiEffect. This is the border of a rectangle one radius larger all round, in the
            // matte: clipped to the preview, all that's left of it covers the corners outside the
            // tile's curve, where what's behind the tile shows.
            Rectangle {
                anchors.fill: parent
                anchors.margins: -Theme.radiusMd
                color: "transparent"
                border.width: Theme.radiusMd
                border.color: tile.matte
                topLeftRadius: Theme.radiusMd
                topRightRadius: Theme.radiusMd
                bottomLeftRadius: Theme.radiusMd * 2
                bottomRightRadius: Theme.radiusMd * 2
            }

            // A media slide with no thumbnail shows text naming its media instead.
            Text {
                objectName: "blankCaption"
                anchors.centerIn: parent
                // The trouble badge takes its place.
                visible: tile.backgroundTrouble === ""
                         && (tile.media ? !tile.hasStill
                                        : picture.text.trim() === "" && tile.content.image.toString() === ""
                                          && !tile.hasStill && tile.backgroundColor === "")
                text: tile.media ? "Media" : "Blank"
                font: Theme.fontCaption
                color: Theme.textTertiary
            }

            VBadge {
                objectName: "backgroundTrouble"
                visible: tile.backgroundTrouble !== ""
                anchors.centerIn: parent
                height: 18
                tone: "danger"
                filled: true
                text: tile.backgroundTrouble
            }

            VBadge {
                id: mediaBadge
                objectName: "mediaBadge"
                visible: tile.media && (tile.duration !== "" || tile.videoShowing)
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: Theme.xs + 2
                height: 18
                tone: tile.videoShowing && !LiveMark.covered ? "live" : "neutral"
                filled: true
                monospace: true
                text: [!tile.videoShowing ? "" : LiveState.backgroundPaused ? "Paused" : "Playing",
                       tile.duration].filter(part => part !== "").join(" · ")
            }

            // Only Show's tiles have this mark. overrideMarker uses the same corner, but only in the song editor.
            VBadge {
                objectName: "ownTimeBadge"
                visible: tile.ownTime !== ""
                anchors.left: parent.left
                // A narrow tile has no room beside the media badge.
                anchors.bottom: mediaBadge.visible ? mediaBadge.top : parent.bottom
                anchors.margins: Theme.xs + 2
                height: 18
                filled: true
                monospace: true
                iconName: "clock"
                text: tile.ownTime
            }

            VBadge {
                objectName: "overrideMarker"
                visible: tile.overrideCount > 0
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.margins: Theme.xs + 2
                height: 18
                tone: "accent"
                filled: true
                text: "Styled · " + tile.overrideCount
            }
        }
    }

    // The live slide's glow is two fading rings outside the border, drawn without MultiEffect. It
    // draws over the card so the preview's corner caps don't cut into it; it covers nothing inside
    // the tile's curve.
    Rectangle {
        objectName: "liveGlow"
        visible: tile.onScreen
        anchors.fill: parent
        anchors.margins: -6
        radius: Theme.radiusMd + 6
        color: "transparent"
        border.width: 3
        border.color: Theme.liveGlowOuter

        Rectangle {
            anchors.fill: parent
            anchors.margins: 3
            radius: Theme.radiusMd + 3
            color: "transparent"
            border.width: 3
            border.color: Theme.liveGlow
        }
    }

    // Crisp outer state border frame (zero MultiEffect).
    Rectangle {
        objectName: "stateBorder"
        anchors.fill: parent
        color: "transparent"
        radius: Theme.radiusMd
        border.width: tile.borderWidth
        border.color: tile.borderColor
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        acceptedButtons: tile.rightClickable ? Qt.LeftButton | Qt.RightButton : Qt.LeftButton
        onClicked: mouse => {
            if (mouse.button === Qt.RightButton)
                tile.rightClicked()
            else
                tile.clicked(mouse.modifiers)
        }
    }

    CutTextBadge {
        objectName: "cutTextBadge"
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.xs + 2
        content: tile.content
    }
    // The preview's other marks are along its bottom edge.
    SlideMacroBadge {
        objectName: "slideMacroBadge"
        anchors.left: parent.left
        anchors.leftMargin: Theme.xs + 2
        y: tile.headerHeight + Theme.xs + 2
        macro: tile.macro
    }
    InCloudMark {
        objectName: "inCloudMark"
        anchors.right: parent.right
        anchors.rightMargin: Theme.xs + 2
        y: tile.headerHeight + Theme.xs + 2
        mediaId: tile.background.id ?? ""
    }
}
