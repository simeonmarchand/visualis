pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Picks a background from the media library: the live one (#98), or a service's, item's,
// song's, or group's default (#99). With imagesOnly, it picks a song's artwork instead (#403).
// Open it with pick(), or bind `currentId` and handle `chosen`. "None" chooses "", and "Color…"
// chooses a solid color as "#RRGGBB" (#399). With mediaOnly, it has neither and picks a media item's
// file (#622). The picker shares the media pane's search.
VDialog {
    id: picker
    title: "Choose Background"
    iconName: "image"
    preferredWidth: 580
    implicitHeight: 480
    focus: true

    // Highlighted as the current choice.
    property string currentId: ""
    // The backgrounds to change differ (#567), so none is highlighted, and None can still clear them.
    property bool mixed: false
    // Lists only still images, for picking a song's artwork (#403).
    property bool imagesOnly: false
    // Offers only the library's files, without None and Color….
    property bool mediaOnly: false
    signal chosen(string id)

    property var then: null

    // Opens with `current` highlighted, or nothing if `mixed`; `then(id)` gets the choice.
    function pick(current, then, mixed = false) {
        picker.mixed = mixed
        picker.currentId = mixed ? "" : current
        picker.then = then
        picker.open()
    }

    function choose(id) {
        picker.chosen(id)
        if (picker.then)
            picker.then(id)
        picker.close()
    }

    contentItem: ColumnLayout {
        spacing: Theme.md

        VSearchField {
            Layout.fillWidth: true
            placeholderText: "Search media"
            text: MediaLibrary.search
            onTextEdited: MediaLibrary.search = text
            onCleared: MediaLibrary.search = ""
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Theme.radiusMd
            color: Theme.bgPanel
            border.width: 1
            border.color: Theme.borderSubtle

            GridView {
                id: grid
                objectName: "backgroundChoices"
                anchors.fill: parent
                anchors.margins: Theme.sm
                clip: true
                cellWidth: Math.max(120, Math.floor(width / 3))
                cellHeight: Math.round((cellWidth - Theme.sm) * 9 / 16) + 34
                model: picker.imagesOnly ? MediaLibrary.assets.filter(a => a.kind === "image") : MediaLibrary.assets

                delegate: Item {
                    id: tile
                    required property var modelData
                    readonly property bool isSelected: tile.modelData.id === picker.currentId
                    width: grid.cellWidth
                    height: grid.cellHeight

                    Rectangle {
                        id: card
                        anchors.fill: parent
                        anchors.margins: Theme.xs
                        radius: Theme.radiusMd
                        color: tile.isSelected
                               ? Theme.accentMuted
                               : (tileMouse.containsMouse ? Theme.bgSurfaceHover : Theme.bgSurface)
                        border.width: tile.isSelected ? 2 : 1
                        border.color: tile.isSelected
                                      ? Theme.accent
                                      : (tileMouse.containsMouse ? Theme.borderStrong : Theme.borderSubtle)

                        Behavior on color {
                            ColorAnimation {
                                duration: Theme.durationFast
                                easing.type: Theme.easingType
                            }
                        }

                        Behavior on border.color {
                            ColorAnimation {
                                duration: Theme.durationFast
                                easing.type: Theme.easingType
                            }
                        }

                        Rectangle {
                            id: frame
                            anchors {
                                left: parent.left
                                right: parent.right
                                top: parent.top
                                margins: 4
                            }
                            height: Math.round(width * 9 / 16)
                            radius: Theme.radiusSm
                            color: Theme.canvasBlack
                            clip: true

                            Image {
                                anchors.fill: parent
                                source: tile.modelData.thumbnail
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                sourceSize.width: 320
                            }

                            // Badge that marks a video background. It uses no MultiEffect.
                            Rectangle {
                                visible: tile.modelData.kind === "video"
                                anchors {
                                    right: parent.right
                                    bottom: parent.bottom
                                    margins: 4
                                }
                                width: videoBadgeRow.implicitWidth + Theme.sm + 2
                                height: 20
                                radius: Theme.radiusPill
                                color: Qt.rgba(Theme.canvasBlack.r, Theme.canvasBlack.g, Theme.canvasBlack.b, 0.72)
                                border.width: 1
                                border.color: Theme.borderDefault

                                RowLayout {
                                    id: videoBadgeRow
                                    anchors.centerIn: parent
                                    spacing: Theme.xs

                                    VIcon {
                                        name: "play"
                                        size: 10
                                        filled: true
                                        color: Theme.textPrimary
                                    }

                                    Text {
                                        text: "Video"
                                        font: Theme.fontCaption
                                        color: Theme.textPrimary
                                    }
                                }
                            }

                            // Checkmark badge on the active background.
                            Rectangle {
                                visible: tile.isSelected
                                anchors {
                                    right: parent.right
                                    top: parent.top
                                    margins: 4
                                }
                                width: 18
                                height: 18
                                radius: Theme.radiusPill
                                color: Theme.accent

                                VIcon {
                                    anchors.centerIn: parent
                                    name: "check"
                                    size: 11
                                    color: Theme.textOnAccent
                                }
                            }
                        }

                        Label {
                            anchors {
                                left: frame.left
                                right: frame.right
                                top: frame.bottom
                                topMargin: 4
                            }
                            text: tile.modelData.name
                            elide: Text.ElideMiddle
                            font: Theme.fontCaption
                            color: tile.isSelected ? Theme.textPrimary : Theme.textSecondary
                        }

                        MouseArea {
                            id: tileMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: picker.choose(tile.modelData.id)
                        }
                    }
                }

                ScrollBar.vertical: VScrollBar {}

                ColumnLayout {
                    anchors.centerIn: parent
                    width: Math.max(0, parent.width - Theme.xl * 2)
                    visible: grid.count === 0
                    spacing: Theme.sm

                    VIcon {
                        name: "image"
                        size: 28
                        color: Theme.textTertiary
                        Layout.alignment: Qt.AlignHCenter
                    }

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        font: Theme.fontBody
                        color: Theme.textSecondary
                        text: MediaLibrary.search !== ""
                              ? "No media matches."
                              : picker.imagesOnly
                                ? "No images yet. Import images in the media pane."
                                : "No media yet. Import images or videos in the media pane."
                    }
                }
            }
        }
    }

    footer: VDialogFooter {
        VButton {
            objectName: "colorBackground"
            text: "Color…"
            variant: "secondary"
            focusPolicy: Qt.NoFocus
            visible: !picker.imagesOnly && !picker.mediaOnly
            onClicked: {
                if (picker.currentId.startsWith("#"))
                    colorDialog.selectedColor = picker.currentId
                colorDialog.open()
            }
        }

        VButton {
            objectName: "noBackground"
            text: "None"
            iconName: "clear-all"
            variant: "secondary"
            focusPolicy: Qt.NoFocus
            visible: !picker.mediaOnly
            enabled: picker.currentId !== "" || picker.mixed
            onClicked: picker.choose("")
        }

        Item { Layout.fillWidth: true }

        // No alpha, because a background fills the output.
        VColorDialog {
            id: colorDialog
            objectName: "backgroundColorDialog"
            onAccepted: picker.choose(selectedColor.toString())
        }

        VButton {
            text: "Close"
            variant: "ghost"
            onClicked: picker.close()
        }
    }
}
