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

    signal clicked(int modifiers)

    readonly property color accentColor: groupColor !== "" ? groupColor : Theme.groupMisc
    readonly property int headerHeight: accentBar.height + labelBar.height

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

        // 3px top color accent strip clipped to match the card's top corner radius cleanly.
        Item {
            id: accentBar
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: 3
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
            height: 24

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
                    tone: "cued"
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
                anchors.centerIn: parent
                visible: lyrics.text.trim() === ""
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
        anchors.fill: parent
        color: "transparent"
        radius: Theme.radiusMd
        border.width: (tile.isCurrent || tile.isSelected || tile.isNext) ? 2 : 1
        border.color: tile.isCurrent ? Theme.live
                    : tile.isSelected ? Theme.accent
                    : tile.isNext ? Theme.cued
                    : mouseArea.containsMouse ? Theme.borderStrong
                    : Theme.borderSubtle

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
