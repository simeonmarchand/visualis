pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The right rail: the live output preview, the layer clear controls and the output settings.
Rectangle {
    id: rightRail
    objectName: "rightRail"
    color: Theme.bgPanel

    property int previewMode: 0       // 0 = Audience, 1 = Stage
    property bool textLive: false
    property bool backgroundLive: false
    property bool backgroundRestorable: false
    property bool anyLive: false
    property bool audienceAssigned: false
    property bool stageAssigned: false

    readonly property bool dialogOpen: outputSettings.dialogOpen
    signal templatesRequested()

    function scrollToTop() {
        rightRailScroll.contentY = 0
    }

    component LayerClearPill: AbstractButton {
        id: pill
        property string labelText: ""
        property string shortcutHint: ""
        property bool layerActive: false

        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        implicitHeight: 32
        leftPadding: Theme.sm
        rightPadding: Theme.sm
        topPadding: 0
        bottomPadding: 0
        Layout.fillWidth: true

        readonly property color fillColor: {
            if (layerActive) {
                if (down)
                    return Theme.livePressed
                return hovered ? Qt.rgba(Theme.live.r, Theme.live.g, Theme.live.b, 0.28) : Theme.liveMuted
            }
            if (down)
                return Theme.bgSurfacePressed
            return hovered ? Theme.bgSurfaceHover : Theme.bgSurface
        }

        contentItem: RowLayout {
            spacing: Theme.xs + 1

            Rectangle {
                Layout.preferredWidth: 6
                Layout.preferredHeight: 6
                radius: Theme.radiusPill
                color: pill.layerActive ? Theme.live : Theme.textTertiary
                opacity: pill.layerActive ? 1.0 : 0.45
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                Layout.fillWidth: true
                text: pill.labelText
                font.pixelSize: Theme.fontSizeCaption
                font.weight: pill.layerActive ? Font.DemiBold : Font.Medium
                color: pill.layerActive ? Theme.textPrimary : (pill.hovered ? Theme.textSecondary : Theme.textTertiary)
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }

            Text {
                visible: pill.shortcutHint !== ""
                text: pill.shortcutHint
                font: Theme.fontMonoCaption
                color: pill.layerActive ? Theme.textSecondary : Theme.textTertiary
                verticalAlignment: Text.AlignVCenter
            }
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: pill.fillColor
            border.width: 1
            border.color: pill.layerActive ? Theme.live : (pill.hovered ? Theme.borderStrong : Theme.borderSubtle)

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
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Top — Live Output Preview Header (spec §6.4: LIVE badge + active display indicator)
        VSectionHeader {
            Layout.fillWidth: true
            title: "Live Output"
            iconName: "monitor"

            VBadge {
                objectName: "previewDisplayBadge"
                visible: rightRail.previewMode === 0 ? rightRail.audienceAssigned : rightRail.stageAssigned
                text: "Display"
                tone: "success"
                showDot: true
            }

            VBadge {
                objectName: "livePreviewBadge"
                visible: rightRail.anyLive
                text: "LIVE"
                tone: "live"
                showDot: true
            }
        }

        // 16:9 Live Preview Canvas + Layer Clear Controls
        ColumnLayout {
            Layout.fillWidth: true
            Layout.margins: Theme.md
            spacing: Theme.sm

            VSegmentedControl {
                objectName: "previewModeToggle"
                Layout.fillWidth: true
                compact: true
                model: ["Audience", "Stage"]
                currentIndex: rightRail.previewMode
                segmentFocusPolicy: Qt.NoFocus
                onActivated: index => rightRail.previewMode = index
            }

            Rectangle {
                id: previewFrame
                objectName: "livePreviewFrame"
                Layout.fillWidth: true
                Layout.preferredHeight: width > 0 ? Math.round(width * 9 / 16) : 150
                color: Theme.canvasBlack
                radius: Theme.radiusMd
                clip: true

                Item {
                    id: audiencePreview
                    objectName: "audiencePreview"
                    anchors.fill: parent
                    anchors.margins: 1
                    visible: rightRail.previewMode === 0

                    BackgroundView {
                        anchors.fill: parent
                    }

                    AudienceLyrics {
                        anchors.fill: parent
                        showsLive: true
                    }

                    // Restrained empty state when nothing is on-air.
                    Item {
                        objectName: "outputClearOverlay"
                        anchors.fill: parent
                        visible: !rightRail.anyLive

                        ColumnLayout {
                            anchors.centerIn: parent
                            spacing: Theme.xs

                            VIcon {
                                Layout.alignment: Qt.AlignHCenter
                                name: "monitor"
                                size: 22
                                color: Theme.textTertiary
                            }

                            Text {
                                Layout.alignment: Qt.AlignHCenter
                                text: "Output Clear"
                                font: Theme.fontCaption
                                color: Theme.textTertiary
                            }
                        }
                    }
                }

                Loader {
                    id: stagePreviewLoader
                    objectName: "stagePreviewLoader"
                    anchors.fill: parent
                    anchors.margins: 1
                    active: rightRail.visible && rightRail.previewMode === 1 && previewFrame.height >= 20
                    visible: rightRail.previewMode === 1
                    sourceComponent: StageDisplay {}
                }

                // Top-z border overlay so BackgroundView never paints over the live frame border.
                Rectangle {
                    anchors.fill: parent
                    z: 3
                    radius: Theme.radiusMd
                    color: "transparent"
                    border.width: 1
                    border.color: rightRail.anyLive ? Theme.live : Theme.borderDefault

                    Behavior on border.color {
                        ColorAnimation {
                            duration: Theme.durationFast
                            easing.type: Theme.easingType
                        }
                    }
                }
            }

            // ProPresenter-inspired Layer Clear Controls
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.xs + 2

                LayerClearPill {
                    objectName: "clearAllButton"
                    labelText: "Clear All"
                    shortcutHint: "Esc"
                    layerActive: rightRail.anyLive
                    onClicked: Commands.run("clear_all")
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.xs + 2

                    LayerClearPill {
                        objectName: "clearTextButton"
                        labelText: "Clear Text"
                        shortcutHint: "C"
                        layerActive: rightRail.textLive
                        onClicked: Commands.run("clear_text")
                    }

                    LayerClearPill {
                        objectName: "clearBackgroundButton"
                        labelText: rightRail.backgroundRestorable ? "Show Bg" : "Clear Bg"
                        shortcutHint: rightRail.backgroundRestorable ? "" : "B"
                        layerActive: rightRail.backgroundLive
                        onClicked: Commands.run(rightRail.backgroundRestorable ? "show_background" : "clear_background")
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.borderSubtle
        }

        // Bottom — Scrollable Output & Settings Panel (eagerly instantiated)
        Flickable {
            id: rightRailScroll
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            contentWidth: width
            contentHeight: outputSettings.implicitHeight + Theme.md * 2
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: VScrollBar {}

            OutputSettings {
                id: outputSettings
                showInlineAlerts: false
                x: Theme.md
                y: Theme.md
                width: Math.max(0, rightRailScroll.width - Theme.md * 2)
                onTemplatesRequested: rightRail.templatesRequested()
            }
        }
    }
}
