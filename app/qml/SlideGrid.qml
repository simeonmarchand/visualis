pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Slides in play order: the library's selected song (Show mode lists a service's items in
// ServiceGridView, #156).
// Each tile renders the slide's content, as the audience output does, under its group's
// color accent and label. Clicking a tile takes it live. The grid marks the live and next slides.
Rectangle {
    id: pane
    color: Theme.bgPanel
    clip: true

    property string title: ""
    property var slides: []
    property string songId: ""   // for Edit…; empty when what's shown isn't a library song
    // Whether what's shown here is what's live, so the live slide is outlined.
    property bool showingLive: false
    property bool arrangementsOpen: false

    signal tileClicked(int index)
    signal editRequested(string songId)

    onSongIdChanged: {
        if (songId === "")
            arrangementsOpen = false
    }

    implicitWidth: contentLayout.implicitWidth
    implicitHeight: contentLayout.implicitHeight

    component ZoomButton: VIconButton {
        Layout.preferredWidth: 24
        Layout.preferredHeight: 24
        Layout.alignment: Qt.AlignVCenter
        iconSize: 14
        focusPolicy: Qt.NoFocus
    }

    ColumnLayout {
        id: contentLayout
        anchors.fill: parent
        spacing: 0

        // Presentation header strip (spec §6.3).
        Rectangle {
            id: headerBar
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            color: Theme.bgPanel

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.md
                spacing: Theme.sm

                // Active song/item title: always keeps at least 72px so narrow panes never collapse it.
                Text {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 72
                    Layout.alignment: Qt.AlignVCenter
                    text: pane.title !== "" ? pane.title : "Slides"
                    font: Theme.fontTitle
                    color: pane.title !== "" ? Theme.textPrimary : Theme.textTertiary
                    elide: Text.ElideRight
                }

                // Secondary slide count pill: hides on narrow panes so primary controls stay clear.
                VBadge {
                    visible: pane.slides.length > 0 && headerBar.width >= 390
                    Layout.alignment: Qt.AlignVCenter
                    tone: "neutral"
                    monospace: true
                    text: pane.slides.length === 1 ? "1 slide" : pane.slides.length + " slides"
                }

                // Compact thumbnail zoom controls: hides only below 290px so title + Edit never overlap.
                RowLayout {
                    id: zoomControls
                    visible: pane.slides.length > 0 && headerBar.width >= 290
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 2

                    ZoomButton {
                        iconName: "zoom-out"
                        tooltipText: "Smaller thumbnails"
                        enabled: zoomSlider.value > zoomSlider.from
                        onClicked: zoomSlider.value = Math.max(zoomSlider.from, zoomSlider.value - 30)
                    }

                    Slider {
                        id: zoomSlider
                        objectName: "slideZoomSlider"
                        Layout.preferredWidth: 72
                        Layout.alignment: Qt.AlignVCenter
                        implicitHeight: 24
                        from: 160
                        to: 340
                        value: 220
                        focusPolicy: Qt.NoFocus
                        hoverEnabled: true

                        background: Rectangle {
                            x: zoomSlider.leftPadding
                            y: zoomSlider.topPadding + zoomSlider.availableHeight / 2 - height / 2
                            implicitWidth: 72
                            implicitHeight: 4
                            width: zoomSlider.availableWidth
                            height: implicitHeight
                            radius: Theme.radiusPill
                            color: Theme.bgSurface
                            border.width: 1
                            border.color: Theme.borderSubtle

                            Rectangle {
                                width: zoomSlider.visualPosition * parent.width
                                height: parent.height
                                radius: Theme.radiusPill
                                color: zoomSlider.pressed || zoomSlider.hovered ? Theme.accent : Theme.borderStrong

                                Behavior on color {
                                    ColorAnimation {
                                        duration: Theme.durationFast
                                        easing.type: Theme.easingType
                                    }
                                }
                            }
                        }

                        handle: Rectangle {
                            x: zoomSlider.leftPadding + zoomSlider.visualPosition * (zoomSlider.availableWidth - width)
                            y: zoomSlider.topPadding + zoomSlider.availableHeight / 2 - height / 2
                            implicitWidth: 12
                            implicitHeight: 12
                            width: implicitWidth
                            height: implicitHeight
                            radius: Theme.radiusPill
                            color: zoomSlider.pressed ? Theme.accent : Theme.textPrimary
                            border.width: 1
                            border.color: zoomSlider.pressed || zoomSlider.hovered ? Theme.borderStrong : Theme.borderDefault
                            scale: zoomSlider.pressed ? 1.12 : (zoomSlider.hovered ? 1.06 : 1.0)

                            Behavior on scale {
                                NumberAnimation {
                                    duration: Theme.durationFast
                                    easing.type: Theme.easingType
                                }
                            }
                            Behavior on color {
                                ColorAnimation {
                                    duration: Theme.durationFast
                                    easing.type: Theme.easingType
                                }
                            }
                        }

                        VTooltip {
                            visible: zoomSlider.hovered && !zoomSlider.pressed
                            text: "Thumbnail size"
                        }
                    }

                    ZoomButton {
                        iconName: "zoom-in"
                        tooltipText: "Larger thumbnails"
                        enabled: zoomSlider.value < zoomSlider.to
                        onClicked: zoomSlider.value = Math.min(zoomSlider.to, zoomSlider.value + 30)
                    }
                }

                Rectangle {
                    visible: zoomControls.visible && pane.songId !== ""
                    Layout.alignment: Qt.AlignVCenter
                    Layout.preferredWidth: 1
                    Layout.preferredHeight: 16
                    color: Theme.borderSubtle
                }

                VButton {
                    objectName: "libraryArrangementsToggle"
                    text: "Arrangements"
                    variant: pane.arrangementsOpen ? "secondary" : "ghost"
                    compact: true
                    iconName: "layers"
                    focusPolicy: Qt.NoFocus
                    visible: pane.songId !== ""
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: pane.arrangementsOpen = !pane.arrangementsOpen
                }

                VButton {
                    objectName: "editSong"
                    text: "Edit…"
                    variant: "ghost"
                    compact: true
                    iconName: "edit"
                    focusPolicy: Qt.NoFocus
                    visible: pane.songId !== ""
                    Layout.alignment: Qt.AlignVCenter
                    onClicked: pane.editRequested(pane.songId)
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

        // Inline ProPresenter-style Arrangements drawer (#189).
        ArrangementBar {
            id: libraryArrangementBar
            objectName: "libraryArrangementBar"
            Layout.fillWidth: true
            z: 2
            songId: pane.songId
            open: pane.arrangementsOpen && pane.songId !== ""
            onFocusRestored: pane.forceActiveFocus()
        }

        // Responsive 16:9 slide grid and calm empty state.
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            GridView {
                id: grid
                objectName: "slideGrid"
                anchors.fill: parent
                // The view's own margins, not anchor margins, so the clip leaves room for the live glow.
                leftMargin: Theme.md
                topMargin: Theme.md
                bottomMargin: Theme.xs
                clip: true
                model: pane.slides

                readonly property int gutter: Theme.md
                readonly property int minTileWidth: Math.round(zoomSlider.value)
                readonly property real tileArea: width - leftMargin
                readonly property int columns: Math.max(1, Math.floor(tileArea / (minTileWidth + gutter)))
                cellWidth: Math.max(1, Math.floor(tileArea / columns))
                // 28px matches SlideTile's constant headerHeight.
                cellHeight: Math.round(Math.max(1, cellWidth - gutter) * 9 / 16) + 28 + gutter
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: VScrollBar {}

                delegate: SlideTile {
                    required property int index
                    required property var modelData
                    objectName: "slideTile" + index
                    width: Math.max(1, grid.cellWidth - grid.gutter)
                    content: modelData.content
                    groupLabel: modelData.groupLabel
                    groupColor: modelData.groupColor
                    slideNumber: index + 1
                    isCurrent: pane.showingLive && index === LiveState.slideIndex
                    isNext: pane.showingLive && index === LiveState.slideIndex + 1
                    onClicked: {
                        pane.forceActiveFocus()   // out of the search field, so keys drive slides again
                        pane.tileClicked(index)
                    }
                }
            }

            // Calm, centered Apple-style empty state when no slides are displayed.
            ColumnLayout {
                anchors.centerIn: parent
                width: Math.max(0, Math.min(parent.width - Theme.xl * 2, 320))
                spacing: Theme.sm
                visible: pane.slides.length === 0

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: 60
                    Layout.preferredHeight: 60
                    radius: Theme.radiusLg
                    color: Theme.bgSurface
                    border.width: 1
                    border.color: Theme.borderSubtle

                    VIcon {
                        anchors.centerIn: parent
                        name: pane.title !== "" ? "show" : "music"
                        size: 32
                        color: Theme.textTertiary
                    }
                }

                Text {
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.xs
                    horizontalAlignment: Text.AlignHCenter
                    text: pane.title !== "" ? "No slides in this item" : "No Song Selected"
                    font: Theme.fontTitle
                    color: Theme.textSecondary
                    wrapMode: Text.WordWrap
                }

                Text {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: pane.title !== ""
                          ? "This item has no slides yet."
                          : "Select a song from the library or an item from the service to view its slides."
                    font: Theme.fontBody
                    color: Theme.textTertiary
                    wrapMode: Text.WordWrap
                }

                VButton {
                    visible: pane.songId !== ""
                    Layout.alignment: Qt.AlignHCenter
                    Layout.topMargin: Theme.xs
                    text: "Edit Song…"
                    variant: "primary"
                    compact: true
                    iconName: "edit"
                    focusPolicy: Qt.NoFocus
                    onClicked: pane.editRequested(pane.songId)
                }
            }
        }
    }
}
