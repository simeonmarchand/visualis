pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The right rail: the live output preview, the layer clear controls, the live background,
// stage layout switcher (#396), stage timers (#372), stage messages (#373), and Templates…. The displays are in Settings
// (#261).
Rectangle {
    id: rightRail
    objectName: "rightRail"
    color: Theme.bgPanel

    property bool textLive: false
    property bool backgroundLive: false
    property bool backgroundRestorable: false
    property bool lowerThirdLive: false
    property bool anyLive: false

    signal templatesRequested()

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
                    return Theme.dangerPressed
                return hovered ? Qt.alpha(Theme.danger, 0.28) : Theme.dangerMuted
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
                color: pill.layerActive ? Theme.danger : Theme.textTertiary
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
            border.color: pill.layerActive ? Theme.danger : (pill.hovered ? Theme.borderStrong : Theme.borderSubtle)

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
                id: displayBadge
                objectName: "previewDisplayBadge"
                // The output this preview represents.
                readonly property string role: PreviewLayout.shownId === "" ? "audience" : "stage"
                // An output that's off (#422) shows black on its display, whatever the preview shows.
                readonly property bool outputOff: OutputController.turnedOff.includes(role)
                // A stage template is on a display only if it's the one the stage output draws.
                visible: OutputController.onDisplay.includes(role)
                         && (role === "audience" || PreviewLayout.shownId === StageLayout.drawnId)
                text: outputOff ? "Off" : "Display"
                tone: outputOff ? "warning"
                    : role === "audience" ? "success" : "next"   // teal marks the stage display in use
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

            // What the preview shows (#162): the audience, or any stage template.
            VComboBox {
                id: previewPicker
                objectName: "previewModeToggle"
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus   // arrow keys and Space belong to the slides
                model: PreviewLayout.options
                textRole: "name"
                valueRole: "id"
                currentIndex: shownIndex()
                // Reads count so it runs again once the model is in.
                function shownIndex(): int { return count > 0 ? indexOfValue(PreviewLayout.shownId) : -1 }
                onActivated: {
                    PreviewLayout.choose(currentValue)
                    currentIndex = Qt.binding(previewPicker.shownIndex)
                }
            }

            // The recessed area behind the output, darker than the panel around it.
            Rectangle {
                objectName: "outputWell"
                Layout.fillWidth: true
                Layout.preferredHeight: previewFrame.height + Theme.sm * 2
                color: Theme.bgRecessed
                radius: Theme.radiusMd + Theme.sm
                border.width: 1
                border.color: Theme.borderSubtle

                Rectangle {
                    id: previewFrame
                    objectName: "livePreviewFrame"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: Theme.sm
                    height: width > 0 ? Math.round(width * 9 / 16) : 150
                    color: Theme.canvasBlack
                    radius: Theme.radiusMd
                    clip: true

                    Item {
                        id: audiencePreview
                        objectName: "audiencePreview"
                        anchors.fill: parent
                        anchors.margins: 1
                        visible: PreviewLayout.shownId === ""

                        BackgroundView {
                            anchors.fill: parent
                        }

                        AudienceLyrics {
                            anchors.fill: parent
                            showsLive: true
                        }

                        AudienceLyrics {
                            objectName: "previewLowerThird"
                            layerPrefix: "lowerThird"
                            liveLayer: "lowerThird"
                            outputRole: "main"
                            anchors.fill: parent
                            showsLive: true
                            showsImage: false
                        }

                        // Empty state shown when nothing is live.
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

                        LiveCover {
                            objectName: "previewCover"
                            anchors.fill: parent
                        }
                    }

                    Loader {
                        id: stagePreviewLoader
                        objectName: "stagePreviewLoader"
                        anchors.fill: parent
                        anchors.margins: 1
                        active: rightRail.visible && PreviewLayout.shownId !== "" && previewFrame.height >= 20
                        visible: PreviewLayout.shownId !== ""
                        // The stage output's view, showing the regions of the chosen template.
                        sourceComponent: StageView {
                            regions: PreviewLayout.regions
                            backgroundColor: PreviewLayout.backgroundColor
                        }
                    }

                    // The preview keeps showing the live state, which returns when the test pattern
                    // (#426) ends.
                    Rectangle {
                        objectName: "previewTestPattern"
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: 1
                        height: 24
                        visible: displayBadge.visible && TestPattern.shownOn.includes(displayBadge.role)
                        color: Theme.bgElevated

                        Text {
                            anchors.centerIn: parent
                            text: "Test pattern up"
                            font: Theme.fontCaption
                            color: Theme.warning
                        }
                    }

                    // Draws the live border in an overlay at the top z-order so BackgroundView never paints over it.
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
            }

            // ProPresenter-inspired Layer Clear Controls
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.xs + 2

                LayerClearPill {
                    objectName: "clearAllButton"
                    labelText: "Clear All"
                    shortcutHint: "Esc"
                    // Clear All removes a cover too (#360).
                    layerActive: rightRail.anyLive || LiveState.cover !== LiveState.None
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

                LayerClearPill {
                    objectName: "clearLowerThirdButton"
                    labelText: "Clear Lower Third"
                    layerActive: rightRail.lowerThirdLive
                    onClicked: Commands.run("clear_lower_third")
                }

                // Covers the audience output (#360). The next slide or a second press uncovers it.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.xs + 2

                    LayerClearPill {
                        objectName: "blackButton"
                        labelText: "Black"
                        shortcutHint: "."
                        layerActive: LiveState.cover === LiveState.Black
                        onClicked: Commands.run("black")
                    }

                    LayerClearPill {
                        id: logoPill
                        objectName: "logoButton"
                        readonly property bool hasLogo: LiveState.logoId !== ""
                        labelText: !hasLogo ? "No Logo" : LiveState.logoAlert !== "" ? "Logo Missing" : "Logo"
                        shortcutHint: "F12"
                        layerActive: LiveState.cover === LiveState.Logo
                        onClicked: Commands.run("logo")

                        // Says where to set a logo, or why the logo didn't show.
                        VTooltip {
                            visible: logoPill.hovered && text !== ""
                            text: !logoPill.hasLogo ? "Set a logo in Settings \u2192 General" : LiveState.logoAlert
                        }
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
                x: Theme.md
                y: Theme.md
                width: Math.max(0, rightRailScroll.width - Theme.md * 2)
                onTemplatesRequested: rightRail.templatesRequested()
            }
        }

        // These are below the scrolling part, so starting a timer or showing a message doesn't move the
        // row the operator just clicked.
        StageTimerStrip {
            Layout.fillWidth: true
        }
        StageMessageStrip {
            Layout.fillWidth: true
        }
    }
}
