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
    property bool propsLive: false
    property bool anyLive: false
    property bool clearable: false   // whether Clear All has something to clear

    signal templatesRequested()

    component RailPill: LayerClearPill {
        Layout.fillWidth: true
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
                // The output this preview represents.
                readonly property string role: PreviewLayout.shownId === "" ? "audience" : "stage"
                // An output that's off (#422) shows black on its display, whatever the preview shows.
                readonly property bool outputOff: OutputController.turnedOff.includes(role)
                // A test pattern (#426) covers what the preview shows.
                readonly property bool patternUp: TestPattern.shownOn.includes(role)
                // A stage template is on a display only if it's the one the stage output draws.
                visible: OutputController.onDisplay.includes(role)
                         && (role === "audience" || PreviewLayout.shownId === StageLayout.drawnId)
                text: outputOff ? "Off" : patternUp ? "Test pattern" : "Display"
                tone: outputOff || patternUp ? "warning"
                    : role === "audience" ? "success" : "next"   // teal marks the stage display in use
                showDot: true
            }

            VBadge {
                objectName: "livePreviewBadge"
                // Lit when anything is on, even a background with no slide, or a cover with nothing under it.
                visible: LiveMark.outputState !== LiveMark.Cleared
                text: LiveMark.outputText
                tone: LiveMark.outputState === LiveMark.Live ? "live" : "neutral"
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

            Label {
                objectName: "previewReadProblem"
                Layout.fillWidth: true
                visible: PreviewLayout.readProblem !== ""
                text: PreviewLayout.readProblem
                font: Theme.fontCaption
                color: Theme.danger
                wrapMode: Text.WordWrap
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
                        readonly property bool clear: !rightRail.anyLive && !previewCover.up
                        anchors.fill: parent
                        anchors.margins: 1
                        visible: PreviewLayout.shownId === ""

                        BackgroundView {
                            anchors.fill: parent
                        }

                        AudienceLyrics {
                            anchors.fill: parent
                            outputAspect: OutputController.audienceAspect
                            covered: previewCover.up
                            showsLive: true
                        }

                        AudienceLyrics {
                            objectName: "previewLowerThird"
                            layerPrefix: "lowerThird"
                            liveLayer: "lowerThird"
                            outputRole: "main"
                            outputAspect: OutputController.audienceAspect
                            covered: previewCover.up
                            anchors.fill: parent
                            showsLive: true
                            showsImage: false
                        }

                        PropsLayer {
                            anchors.fill: parent
                            outputAspect: OutputController.audienceAspect
                        }

                        // Empty state shown when nothing is live.
                        Item {
                            objectName: "outputClearOverlay"
                            anchors.fill: parent
                            visible: audiencePreview.clear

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
                            id: previewCover
                            objectName: "previewCover"
                            anchors.fill: parent
                        }

                        // The audience's mask (#436), as its output draws it. It is hidden while
                        // "Output Clear" shows, so that the text is readable.
                        Loader {
                            anchors.fill: parent
                            active: !audiencePreview.clear && OutputMasks.maskedRoles.includes("audience")
                            sourceComponent: OutputMask {
                                objectName: "previewMask"
                                role: "audience"
                                outputAspect: OutputController.audienceAspect
                            }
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
                        sourceComponent: FittedStageView {
                            regions: PreviewLayout.regions
                            backgroundColor: PreviewLayout.backgroundColor
                            layoutAspect: StageLayout.aspectOn(PreviewLayout.layoutAspect, OutputController.aspects.stage)
                        }
                    }

                    // Draws the live border in an overlay at the top z-order so BackgroundView never paints over it.
                    Rectangle {
                        objectName: "livePreviewBorder"
                        anchors.fill: parent
                        z: 3
                        radius: Theme.radiusMd
                        color: "transparent"
                        border.width: 1
                        border.color: LiveMark.outputState === LiveMark.Live ? Theme.live
                                    : LiveMark.outputState === LiveMark.Cleared ? Theme.borderDefault
                                    : Theme.offScreen
                    }
                }
            }

            // ProPresenter-inspired Layer Clear Controls
            ColumnLayout {
                Layout.fillWidth: true
                spacing: Theme.xs + 2

                RailPill {
                    objectName: "clearAllButton"
                    text: "Clear All"
                    shortcutHint: "Esc"
                    layerActive: rightRail.clearable
                    onClicked: Commands.run("clear_all")
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.xs + 2

                    RailPill {
                        objectName: "clearTextButton"
                        text: "Clear Text"
                        shortcutHint: "C"
                        layerActive: rightRail.textLive
                        onClicked: Commands.run("clear_text")
                    }

                    RailPill {
                        objectName: "clearBackgroundButton"
                        text: rightRail.backgroundRestorable ? "Show Bg" : "Clear Bg"
                        shortcutHint: rightRail.backgroundRestorable ? "" : "B"
                        layerActive: rightRail.backgroundLive
                        onClicked: Commands.run(rightRail.backgroundRestorable ? "show_background" : "clear_background")
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.xs + 2

                    RailPill {
                        objectName: "clearLowerThirdButton"
                        text: "Clear Lower Third"
                        rightPadding: Theme.xs   // so both fit the narrowest rail
                        layerActive: rightRail.lowerThirdLive
                        onClicked: Commands.run("clear_lower_third")
                    }

                    RailPill {
                        objectName: "clearPropsButton"
                        text: "Clear Props"
                        rightPadding: Theme.xs   // so both fit the narrowest rail
                        layerActive: rightRail.propsLive
                        onClicked: Commands.run("clear_props")
                    }
                }

                // Covers the audience output (#360). The next slide or a second press uncovers it.
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.xs + 2

                    RailPill {
                        objectName: "blackButton"
                        text: "Black"
                        shortcutHint: "."
                        layerActive: LiveState.cover === LiveState.Black
                        onClicked: Commands.run("black")
                    }

                    RailPill {
                        id: logoPill
                        objectName: "logoButton"
                        readonly property bool hasLogo: LiveState.logoId !== ""
                        text: ChurchLogo.readProblem !== "" || LiveState.logoAlert !== "" ? "Logo Missing"
                            : hasLogo ? "Logo" : "No Logo"
                        shortcutHint: "F12"
                        layerActive: LiveState.cover === LiveState.Logo
                        onClicked: Commands.run("logo")

                        // Says where to set a logo, or why the logo didn't show.
                        VTooltip {
                            visible: logoPill.hovered && text !== ""
                            objectName: "logoTooltip"
                            text: ChurchLogo.readProblem !== "" ? ChurchLogo.readProblem
                                : logoPill.hasLogo ? LiveState.logoAlert : "Set a logo in Settings \u2192 General"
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

        // These are below the scrolling part. When a slide goes live, a timer starts or a message shows, the
        // row the operator just clicked doesn't move.
        SlideTimerRow {
            Layout.fillWidth: true
        }
        StageTimerStrip {
            Layout.fillWidth: true
        }
        StageMessageStrip {
            Layout.fillWidth: true
        }
    }
}
