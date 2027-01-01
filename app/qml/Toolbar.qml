pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The operator window's toolbar (spec §6.1): the mode buttons, the title of what the center
// shows, the MIDI light, the output on/off pills, the right rail toggle and Clear All.
Rectangle {
    id: toolbar
    objectName: "operatorToolbar"
    Layout.fillWidth: true
    Layout.preferredHeight: 44
    color: Theme.bgWindow

    property string mode: "show"
    property var modes: []   // Main's modes: name, label, icon, view
    property string title: ""
    property string subtitle: ""
    property bool clearable: false   // whether Clear All has something to clear
    property bool rightRailVisible: true
    property bool rightRailAvailable: true   // false in a mode that hides the rail

    signal modeRequested(string mode)
    signal editStageRequested()
    signal settingsRequested(string tab)
    signal outputToggleRequested(string role)
    signal rightRailToggled()
    signal searchLeft()
    signal songEditRequested(string songId)
    signal showRequested()

    // As the window narrows, the toolbar gives up space in this order (#559):
    // 1. The app's name, when the title would otherwise be cut.
    // 2. Some of the search field's width and the title's, until the title is `readableTitleWidth` wide.
    // 3. The Edit Stage… label.
    // 4. The rest of the title.
    // 5. The app's icon.
    // 6. The MIDI light's caption. Its dot stays.
    // Clear All's label and tag never shrink or hide (#582). A layout shrinks all its items at once, so
    // the sum below is needed to keep this order. The sum is the width left when Edit Stage… shows only
    // its icon and the search field is at its narrowest. It is negative when the app's icon doesn't fit
    // either. With every pill off, a 900 px window has about 10 px to spare after step 6. A new toolbar
    // item must be added to the sum, and another item must give up space for it.
    readonly property real searchWidth: 220
    readonly property real narrowSearchWidth: 104
    readonly property real readableTitleWidth: Math.min(100, titles.implicitWidth)
    readonly property real labelRoom: width - 2 * Theme.md - 2 * zones.spacing - 2 * leftZone.spacing
        - brandIcon.implicitWidth - modeButtons.implicitWidth
        - (editStageButton.iconSize + editStageButton.leftPadding + editStageButton.rightPadding)
        - (rightZone.implicitWidth - searchWidth + narrowSearchWidth)
        - (midiLight.visible ? midiLight.captionedWidth - midiLight.implicitWidth : 0)
    readonly property bool midiCaptionFits: labelRoom + brandIcon.implicitWidth + leftZone.spacing >= 0
    readonly property bool brandIconFits: labelRoom >= 0
    readonly property bool editStageLabelFits: labelRoom >= editStageLabel.room + readableTitleWidth
    readonly property bool brandNameFits: labelRoom >= editStageLabel.room
        + brandName.implicitWidth + leftZone.spacing
        + searchWidth - narrowSearchWidth + titles.implicitWidth

    component ButtonLabel: TextMetrics {
        readonly property real room: Math.ceil(advanceWidth) + Theme.xs + 2   // with VButton's gap after the icon
        font: Theme.fontBodyMedium
    }
    ButtonLabel { id: editStageLabel; text: "Edit Stage…" }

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
        property bool captionShown: true
        required property VMenu menu   // for a right-click (#572)
        // The pill's width with its caption, whether or not the caption is shown.
        readonly property real captionedWidth: dot.width + dotRow.spacing + Math.ceil(caption.implicitWidth)
                                               + Theme.sm * 2

        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        implicitWidth: dotRow.implicitWidth + Theme.sm * 2
        implicitHeight: 24
        padding: 0

        MenuTarget {
            anchors.fill: parent
            key: "pill:" + dotPill.objectName
            markInset: 1   // the pill's outline shows its state
            markRadius: height / 2
            menuFor: () => dotPill.menu
        }

        contentItem: Item {
            implicitWidth: dotRow.implicitWidth
            implicitHeight: dotRow.implicitHeight

            RowLayout {
                id: dotRow
                anchors.centerIn: parent
                spacing: Theme.xs + 1

                Rectangle {
                    id: dot
                    objectName: dotPill.objectName + "Dot"
                    Layout.preferredWidth: 6
                    Layout.preferredHeight: 6
                    radius: Theme.radiusPill
                    color: dotPill.dotColor
                }

                Text {
                    id: caption
                    visible: dotPill.captionShown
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
        readonly property var info: OutputController.role(role)
        readonly property string title: info.title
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
        onClicked: toolbar.outputToggleRequested(role)

        // Turn Off comes last, because it changes what people see.
        menu: VMenu {
            objectName: pill.role + "OutputMenu"

            VMenu {
                id: displayMenu
                objectName: pill.role + "OutputDisplays"
                title: "Display"
                enabled: displays.count > 0
                ChoiceItems {
                    id: displays
                    menu: displayMenu
                    entries: OutputController.displayChoices[pill.role]
                    chosen: OutputController.displayChoice[pill.role]
                    entryObjectNamePrefix: pill.role + "OutputDisplay_"
                    // One slip here during a service must not take the audience's display away. While displays
                    // reconnect, an output can be off its display for a moment, so none is offered.
                    refusalOf: id => {
                        if (OutputController.settling)
                            return "The displays are changing. Try again in a few seconds."
                        const user = OutputController.otherDisplayUsers[pill.role][id]
                        return user ? user + " uses this display. You can change that in Settings \u2192 Displays." : ""
                    }
                    onPicked: id => OutputController.chooseDisplay(pill.role, id)
                }
            }
            VMenuItem {
                objectName: pill.role + "OutputSettings"
                text: "Displays Settings…"
                onTriggered: toolbar.settingsRequested("Displays")
            }
            VMenuSeparator {}
            ButtonItem {
                objectName: pill.role + "OutputTurn"
                button: pill
                label: pill.off ? "Turn On" : "Turn Off"
                key: pill.shortcutText
            }
        }

        VTooltip {
            objectName: pill.role + "OutputTip"
            visible: pill.hovered
            text: pill.off ? pill.title + (pill.onDisplay ? " is off, showing " + pill.info.offShows + "."
                                                          : " is off and has no display yet.")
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

    // This is under the toolbar's controls, so it gets a right-click only where no control has its own menu (#572).
    MenuTarget {
        anchors.fill: parent
        key: "toolbar"
        menuFor: () => toolbar.rightRailAvailable ? toolbarMenu : null
    }
    VMenu {
        id: toolbarMenu
        objectName: "toolbarMenu"
        ButtonItem { objectName: "toolbarRail"; button: railToggle; label: railToggle.tooltipText }
    }

    RowLayout {
        id: zones
        anchors.fill: parent
        anchors.leftMargin: Theme.md
        anchors.rightMargin: Theme.md
        spacing: Theme.sm

        // Left zone: subtle branding + quick actions
        RowLayout {
            id: leftZone
            spacing: Theme.sm

            VIcon {
                id: brandIcon
                objectName: "toolbarBrandIcon"
                visible: toolbar.brandIconFits
                name: "layers"
                size: 16
                color: Theme.accent
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                id: brandName
                objectName: "toolbarBrandName"
                visible: toolbar.brandNameFits
                text: "Visualis"
                font: Theme.fontBodyMedium
                color: Theme.textPrimary
                Layout.alignment: Qt.AlignVCenter
            }

            RowLayout {
                id: modeButtons
                spacing: leftZone.spacing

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
            }

            // Opens the stage's template in Theme mode (#559). The Stage pill on the right turns the
            // output on and off.
            VButton {
                id: editStageButton
                objectName: "toolbarEditStageButton"
                text: toolbar.editStageLabelFits ? editStageLabel.text : ""
                Accessible.name: editStageLabel.text   // also while the label doesn't fit
                iconName: "edit-stage"
                variant: "ghost"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: toolbar.editStageRequested()

                VTooltip {
                    visible: editStageButton.hovered
                    text: "Edit Stage… opens the template the stage output uses."
                }
            }
        }

        // Center zone: active song/service title and subtitle
        ColumnLayout {
            id: titles
            Layout.fillWidth: true
            Layout.minimumWidth: Math.max(0, Math.min(toolbar.readableTitleWidth, toolbar.labelRoom))
            spacing: 0

            Text {
                objectName: "toolbarTitle"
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

        // Right zone: search, output on/off pills, right rail toggle, Clear All
        RowLayout {
            id: rightZone
            spacing: Theme.xs + 2

            VSearchField {
                id: searchField
                objectName: "globalSearchField"
                Layout.fillWidth: true
                Layout.minimumWidth: toolbar.narrowSearchWidth
                Layout.preferredWidth: toolbar.searchWidth
                Layout.maximumWidth: toolbar.searchWidth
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
                captionShown: toolbar.midiCaptionFits
                tone: Theme.warning
                tinted: off
                dotColor: failed || off ? Theme.warning
                        : MidiInputs.receiving ? Theme.success
                        : MidiInputs.listening ? Qt.alpha(Theme.success, 0.45) : Theme.textTertiary
                labelColor: off ? Theme.warning : (hovered ? Theme.textPrimary : Theme.textSecondary)
                onClicked: InputMappings.midiEnabled = !InputMappings.midiEnabled

                menu: VMenu {
                    objectName: "midiMenu"
                    VMenuItem {
                        objectName: "midiSettings"
                        text: "MIDI Settings…"
                        onTriggered: toolbar.settingsRequested("MIDI")
                    }
                    VMenuItem {
                        objectName: "midiMappings"
                        text: "Mappings…"
                        onTriggered: toolbar.settingsRequested("Mappings")
                    }
                    VMenuSeparator {}
                    ButtonItem {
                        objectName: "midiTurn"
                        button: midiLight
                        label: midiLight.off ? "Turn On" : "Turn Off"
                    }
                }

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
                shortcutText: "\u21E7\u23181"
            }

            OutputToggle {
                role: "stage"
                shortcutText: "\u21E7\u23182"
            }

            // Shown only once the livestream output has a display (#386), because most services
            // won't use it.
            OutputToggle {
                visible: OutputController.chosen.includes("livestream")
                role: "livestream"
                shortcutText: "\u21E7\u2318L"
            }

            VIconButton {
                objectName: "outputDisplaySettings"
                iconName: "monitor"
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: "Settings \u2192 Displays"
                onClicked: toolbar.settingsRequested("Displays")
            }

            VIconButton {
                id: railToggle
                objectName: "toggleRightRail"
                visible: toolbar.rightRailAvailable
                iconName: "sidebar-right"
                active: toolbar.rightRailVisible
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: toolbar.rightRailVisible ? "Hide Preview & Outputs" : "Show Preview & Outputs"
                onClicked: toolbar.rightRailToggled()
            }

            // Clear All (#582) is the same in every mode. It comes last, so it stays in place when a
            // mode hides the right rail toggle. It keeps one width, so the other controls here don't move
            // when a cover goes up. The gap keeps a click that just misses the toggle from clearing
            // everything. Esc clears only in Show mode.
            LayerClearPill {
                id: clearAll
                objectName: "toolbarClearAll"
                Layout.leftMargin: Theme.md
                implicitHeight: 28
                text: "Clear All"
                idleLabelColor: Theme.textSecondary
                layerActive: toolbar.clearable
                tag: LiveMark.covered ? LiveMark.outputText : ""
                reservedTag: LiveMark.longestCoverText
                onClicked: Commands.run("clear_all")

                // No menu, and not the toolbar's either, because that isn't about this button. The rail's Clear All has one.
                MenuTarget {
                    anchors.fill: parent
                    key: "button:toolbarClearAll"
                    menuFor: () => null
                }

                VTooltip {
                    objectName: "toolbarClearAllTip"
                    visible: clearAll.hovered
                    text: "Clears the text, lower third and background, turns off black or the logo, and ends a test pattern."
                    shortcutText: toolbar.mode === "show" ? "Esc" : ""
                }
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
