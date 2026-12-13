pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Picks a background from the media library: the live one (#98), or a service's, item's,
// song's, or group's default (#99). With imagesOnly, it picks a song's artwork instead (#403).
// Open it with pick(), or bind `currentId` and handle `chosen`. "None" chooses "". The picker
// shares the media pane's search.
Popup {
    id: picker
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(580, parent.width - 48) : 580
    height: parent ? Math.min(480, parent.height - 48) : 480
    modal: true
    focus: true
    padding: 0

    // Highlighted as the current choice.
    property string currentId: ""
    property string title: "Choose Background"
    // Lists only still images, for picking a song's artwork (#403).
    property bool imagesOnly: false
    signal chosen(string id)

    property var then: null

    // It's a modal choice like a dialog, so it also blocks Main's output keys (#145, #280).
    CountsAsOpen { open: picker.visible }
    // A click on a tile or None closes the picker, so the second click of a double-click would
    // land on what's under it, such as a slide tile in Show (#493).
    SecondClickGuard { popup: picker }

    // Opens with `current` highlighted; `then(id)` gets the choice.
    function pick(current, then) {
        picker.currentId = current
        picker.then = then
        picker.open()
    }

    function choose(id) {
        picker.chosen(id)
        if (picker.then)
            picker.then(id)
        picker.close()
    }

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    background: Rectangle {
        radius: Theme.radiusLg
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                leftMargin: Theme.radiusLg
                rightMargin: Theme.radiusLg
                topMargin: 1
            }
            height: 1
            color: Theme.innerHighlight
        }
    }

    contentItem: ColumnLayout {
        spacing: 0

        // Header bar
        Item {
            Layout.fillWidth: true
            implicitHeight: headerRow.implicitHeight + Theme.lg * 2

            RowLayout {
                id: headerRow
                anchors {
                    left: parent.left
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                    leftMargin: 20
                    rightMargin: 16
                }
                spacing: Theme.sm + 2

                VIcon {
                    name: "image"
                    size: 18
                    color: Theme.accent
                    Layout.alignment: Qt.AlignVCenter
                }

                Label {
                    text: picker.title
                    font: Theme.fontTitle
                    color: Theme.textPrimary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                }

                VIconButton {
                    iconName: "x"
                    iconSize: 15
                    tooltipText: "Close"
                    shortcutText: "Esc"
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: picker.close()
                }
            }

            Rectangle {
                anchors {
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                    leftMargin: 1
                    rightMargin: 1
                }
                height: 1
                color: Theme.borderSubtle
            }
        }

        // Body: search bar + 16:9 media grid
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 20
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

                                // Video indicator badge (zero MultiEffect)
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

                                // Active selection checkmark badge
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

        // Footer bar
        Item {
            Layout.fillWidth: true
            implicitHeight: footerRow.implicitHeight + Theme.lg * 2

            Rectangle {
                anchors {
                    left: parent.left
                    right: parent.right
                    top: parent.top
                    leftMargin: 1
                    rightMargin: 1
                }
                height: 1
                color: Theme.borderSubtle
            }

            RowLayout {
                id: footerRow
                anchors {
                    left: parent.left
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                    leftMargin: 20
                    rightMargin: 20
                }
                spacing: Theme.sm

                VButton {
                    objectName: "noBackground"
                    text: "None"
                    iconName: "clear-all"
                    variant: "secondary"
                    focusPolicy: Qt.NoFocus
                    enabled: picker.currentId !== ""
                    onClicked: picker.choose("")
                }

                Item { Layout.fillWidth: true }

                VButton {
                    text: "Close"
                    variant: "ghost"
                    onClicked: picker.close()
                }
            }
        }
    }
}
