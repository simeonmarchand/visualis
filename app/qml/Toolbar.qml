pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The operator window's toolbar (spec §6.1): the mode buttons, the title of what the center
// shows, the MIDI light, the output on/off pills, Clear All and the right rail toggle.
Rectangle {
    id: toolbar
    Layout.fillWidth: true
    Layout.preferredHeight: 44
    color: Theme.bgWindow

    property string mode: "show"
    property var modes: []   // Main's modes: name, label, icon, view
    property string title: ""
    property string subtitle: ""
    property bool anyLive: false
    property bool rightRailVisible: true

    signal modeRequested(string mode)
    signal templatesRequested()
    signal outputsRequested()
    signal rightRailToggled()
    signal searchLeft()
    signal songEditRequested(string songId)
    signal showRequested()

    // A pill with a status dot and a caption. The output and MIDI buttons use this shape. A tinted
    // pill has a fill and outline in `tone`. Outputs that are on or off and MIDI that's off use it.
    // An untinted pill shows a hover and pressed fill. If it's framed, it also has a plain fill and outline.
    component DotPill: AbstractButton {
        id: dotPill
        property color dotColor
        property color labelColor
        property color tone
        property bool tinted: false
        property bool framed: false

        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        implicitWidth: dotRow.implicitWidth + Theme.sm * 2
        implicitHeight: 24
        padding: 0

        contentItem: Item {
            implicitWidth: dotRow.implicitWidth
            implicitHeight: dotRow.implicitHeight

            RowLayout {
                id: dotRow
                anchors.centerIn: parent
                spacing: Theme.xs + 1

                Rectangle {
                    objectName: dotPill.objectName + "Dot"
                    Layout.preferredWidth: 6
                    Layout.preferredHeight: 6
                    radius: Theme.radiusPill
                    color: dotPill.dotColor
                }

                Text {
                    text: dotPill.text
                    font: Theme.fontCaption
                    color: dotPill.labelColor
                }
            }
        }

        background: Rectangle {
            radius: Theme.radiusPill
            color: dotPill.tinted ? Qt.alpha(dotPill.tone, dotPill.down ? 0.30 : (dotPill.hovered ? 0.25 : 0.18))
                 : dotPill.down ? Theme.bgSurfacePressed
                 : dotPill.hovered ? Theme.bgSurfaceHover : (dotPill.framed ? Theme.bgSurface : "transparent")
            border.width: dotPill.tinted || dotPill.framed ? 1 : 0
            border.color: dotPill.tinted ? Qt.alpha(dotPill.tone, dotPill.hovered ? 0.55 : 0.35)
                                         : (dotPill.hovered ? Theme.borderStrong : Theme.borderDefault)

            Behavior on color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }
        }
    }

    // An output's on/off pill (#422), like ProPresenter's Audience and Stage buttons. The pill is green
    // while the output is on a display, amber with "Off" while it's turned off, and plain while it waits for a display.
    component OutputToggle: DotPill {
        id: pill
        required property string role
        required property string title
        property string shortcutText: ""
        readonly property bool off: OutputController.turnedOff.includes(role)
        readonly property bool onDisplay: OutputController.onDisplay.includes(role)
        readonly property bool waiting: !off && !onDisplay
        // The dot and label colour. A waiting pill keeps the plain background around it.
        tone: off ? Theme.warning : (onDisplay ? Theme.success : Theme.textSecondary)
        tinted: !waiting
        framed: true

        objectName: role + "OutputToggle"
        text: off ? title + " Off" : title
        dotColor: tone
        labelColor: waiting && hovered ? Theme.textPrimary : tone
        onClicked: OutputController.toggle(role)

        VTooltip {
            objectName: pill.role + "OutputTip"
            visible: pill.hovered
            // The livestream shows its background when off (#386): black would black out a keyed stream.
            text: pill.off ? pill.title + (!pill.onDisplay ? " is off and has no display yet."
                                           : pill.role === "livestream" ? " is off, showing only its background."
                                           : " is off, showing black.")
                             + " Click to turn it on."
                           : pill.title + ": " + (OutputController.status[pill.role] ?? "") + ". Click to turn it off."
            shortcutText: pill.shortcutText
        }
    }

    // Cmd+F: into the search field, its text selected so typing replaces the last search.
    function focusSearch() {
        searchField.forceActiveFocus()
        searchField.selectAll()
    }

    SearchPanel {
        id: searchPanel
        field: searchField
        onLeaveRequested: toolbar.searchLeft()
        onSongEditRequested: songId => toolbar.songEditRequested(songId)
        onShowRequested: toolbar.showRequested()
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.md
        anchors.rightMargin: Theme.md
        spacing: Theme.sm

        // Left zone: subtle branding + quick actions
        RowLayout {
            spacing: Theme.sm

            VIcon {
                name: "layers"
                size: 16
                color: Theme.accent
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                text: "Visualis"
                font: Theme.fontBodyMedium
                color: Theme.textPrimary
                Layout.alignment: Qt.AlignVCenter
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.preferredHeight: 16
                color: Theme.borderSubtle
                Layout.alignment: Qt.AlignVCenter
            }

            Repeater {
                model: toolbar.modes
                delegate: VIconButton {
                    required property var modelData
                    required property int index
                    objectName: "mode" + modelData.label + "Button"
                    iconName: modelData.icon
                    active: toolbar.mode === modelData.name
                    enabled: modelData.view.available
                    compact: true
                    focusPolicy: Qt.NoFocus
                    tooltipText: modelData.label
                    shortcutText: "\u2318" + (index + 1)
                    onClicked: toolbar.modeRequested(modelData.name)
                }
            }

            Rectangle {
                Layout.preferredWidth: 1
                Layout.preferredHeight: 16
                color: Theme.borderSubtle
                Layout.alignment: Qt.AlignVCenter
            }

            VButton {
                objectName: "toolbarTemplatesButton"
                text: "Templates…"
                iconName: "palette"
                variant: "ghost"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: toolbar.templatesRequested()
            }
        }

        // Center zone: active song/service title and subtitle
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0

            Text {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: toolbar.title
                font: Theme.fontBodyMedium
                color: Theme.textPrimary
                elide: Text.ElideRight
            }

            Text {
                objectName: "toolbarSubtitle"
                Layout.fillWidth: true
                visible: text !== ""
                horizontalAlignment: Text.AlignHCenter
                text: toolbar.subtitle
                font: Theme.fontCaption
                color: Theme.textSecondary
                elide: Text.ElideRight
            }
        }

        // Right zone: search, output status pill, quick clear all, right rail toggle
        RowLayout {
            spacing: Theme.xs + 2

            VSearchField {
                id: searchField
                objectName: "globalSearchField"
                Layout.preferredWidth: 220
                placeholderText: "Search  \u2318F"
                onTextChanged: GlobalSearch.query = text
                onAccepted: searchPanel.activateCurrent()
                Keys.onDownPressed: searchPanel.move(1)
                Keys.onUpPressed: searchPanel.move(-1)
            }

            // The MIDI light (#383) flashes as each message arrives from the inputs in use, and is
            // dim green while one is connected. It warns when MIDI couldn't start, and is hidden
            // where the platform has no MIDI yet. A click turns MIDI off and on (#384), like the
            // output pills beside it. When MIDI is off, the pill is amber, says "MIDI Off", and doesn't flash.
            DotPill {
                id: midiLight
                readonly property bool failed: MidiInputs.unavailableReason !== ""
                readonly property bool off: !InputMappings.midiEnabled
                objectName: "midiActivityLight"
                visible: MidiInputs.supported
                text: off ? "MIDI Off" : "MIDI"
                tone: Theme.warning
                tinted: off
                dotColor: failed || off ? Theme.warning
                        : MidiInputs.receiving ? Theme.success
                        : MidiInputs.listening ? Qt.alpha(Theme.success, 0.45) : Theme.textTertiary
                labelColor: off ? Theme.warning : (hovered ? Theme.textPrimary : Theme.textSecondary)
                onClicked: InputMappings.midiEnabled = !InputMappings.midiEnabled

                VTooltip {
                    visible: midiLight.hovered
                    text: {
                        // The reason MIDI can't start matters more than MIDI being off, so this caption stays.
                        const status = midiLight.failed ? MidiInputs.unavailableReason
                                     : midiLight.off ? "MIDI is off: cues are logged but run nothing."
                                     : MidiInputs.listening ? "MIDI: listening." : "MIDI: no input connected."
                        const click = midiLight.off ? "Click to turn MIDI on." : "Click to turn MIDI off."
                        return status + " " + click + " Settings \u2192 MIDI has the inputs and the cue log."
                    }
                }
            }

            OutputToggle {
                role: "audience"
                title: "Audience"
                shortcutText: "\u21E7\u23181"
            }

            OutputToggle {
                role: "stage"
                title: "Stage"
                shortcutText: "\u21E7\u23182"
            }

            // Only once the livestream output has a display (#386): most services won't use it.
            OutputToggle {
                visible: OutputController.chosen.includes("livestream")
                role: "livestream"
                title: "Livestream"
                shortcutText: "\u21E7\u2318L"
            }

            VIconButton {
                objectName: "outputDisplaySettings"
                iconName: "monitor"
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: "Settings \u2192 Displays"
                onClicked: toolbar.outputsRequested()
            }

            VIconButton {
                objectName: "toolbarClearAll"
                iconName: "clear-all"
                danger: true
                active: toolbar.anyLive
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: "Clear All"
                shortcutText: "Esc"
                onClicked: Commands.run("clear_all")
            }

            VIconButton {
                objectName: "toggleRightRail"
                visible: toolbar.mode !== "edit"
                iconName: "sidebar-right"
                active: toolbar.rightRailVisible
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: toolbar.rightRailVisible ? "Hide Preview & Outputs" : "Show Preview & Outputs"
                onClicked: toolbar.rightRailToggled()
            }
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
