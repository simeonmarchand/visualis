pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// One slide in the grid: top group color accent bar, compact label header with slide index
// and live/next status badges, and a 16:9 preview drawn through the audience's lyrics layer.
Item {
    id: tile

    property slideContent content
    property string groupLabel
    property string groupColor
    property bool isCurrent: false
    property bool isNext: false
    // In the song editor (#95): picked for styling, and how many template properties it overrides.
    property bool isSelected: false
    property int overrideCount: 0
    // Optional 1-based slide index shown in the label bar when > 0.
    property int slideNumber: 0
    // The first tile of a song's group, where slideMaps sets groupStart, shows the letter that
    // jumps to the group with Shift (#429). The badge reads revision so it updates after an edit
    // in the Groups pane in Settings.
    property bool groupStart: false
    readonly property string hotKey: groupStart && GroupLibrary.revision >= 0 ? GroupLibrary.hotKeyFor(groupLabel) : ""

    signal clicked(int modifiers)

    readonly property color accentColor: Theme.groupFill(groupColor)
    // The live border is orange and thicker, the next border is teal, and the selection border is
    // blue, so no two states look alike.
    readonly property int borderWidth: tile.isCurrent ? 3 : (tile.isSelected || tile.isNext) ? 2 : 1
    readonly property color borderColor: tile.isCurrent ? Theme.live
                                        : tile.isSelected ? Theme.accent
                                        : tile.isNext ? Theme.next
                                        : mouseArea.containsMouse ? Theme.borderStrong
                                        : Theme.borderSubtle
    // Constant 28px header (accent + label bar) fits cleanly in SongPreview's cellHeight (+34).
    readonly property int headerHeight: 28

    height: headerHeight + preview.height

    // The live slide's glow is two fading rings outside the border, drawn without MultiEffect.
    Rectangle {
        objectName: "liveGlow"
        visible: tile.isCurrent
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

        // Compact header bar: slide number, group label, and LIVE / NEXT status badge.
        Item {
            id: labelBar
            anchors.top: accentBar.bottom
            anchors.left: parent.left
            anchors.right: parent.right
            height: tile.headerHeight - accentBar.height

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm - 2
                spacing: Theme.xs + 2

                Text {
                    visible: tile.slideNumber > 0
                    text: String(tile.slideNumber)
                    font: Theme.fontMonoCaption
                    color: Theme.textTertiary
                    Layout.alignment: Qt.AlignVCenter
                }

                VBadge {
                    objectName: "hotKeyBadge"
                    visible: tile.hotKey !== ""
                    Layout.alignment: Qt.AlignVCenter
                    Layout.preferredHeight: 18
                    tone: "custom"
                    customColor: tile.accentColor
                    monospace: true
                    text: tile.hotKey
                }

                Text {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.alignment: Qt.AlignVCenter
                    text: tile.groupLabel
                    font: Theme.fontCaption
                    color: Theme.textPrimary
                    elide: Text.ElideRight
                }

                VBadge {
                    visible: tile.isCurrent
                    Layout.alignment: Qt.AlignVCenter
                    Layout.preferredHeight: 18
                    tone: "live"
                    filled: true
                    text: "LIVE"
                }

                VBadge {
                    visible: !tile.isCurrent && tile.isNext
                    Layout.alignment: Qt.AlignVCenter
                    Layout.preferredHeight: 18
                    tone: "next"
                    text: "NEXT"
                }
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

            AudienceLyrics {
                id: lyrics
                anchors.fill: parent
                content: tile.content
                showsLive: false
            }

            Text {
                objectName: "blankCaption"
                anchors.centerIn: parent
                visible: lyrics.text.trim() === "" && tile.content.image.toString() === ""
                text: "Blank"
                font: Theme.fontCaption
                color: Theme.textTertiary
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

    // Crisp outer state border frame (zero MultiEffect).
    Rectangle {
        objectName: "stateBorder"
        anchors.fill: parent
        color: "transparent"
        radius: Theme.radiusMd
        border.width: tile.borderWidth
        border.color: tile.borderColor

        Behavior on border.color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: mouse => tile.clicked(mouse.modifiers)
    }
}
