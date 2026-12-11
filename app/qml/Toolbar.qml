pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The operator window's toolbar (spec §6.1): the mode buttons, the title of what the center
// shows, the output on/off pills, Clear All and the right rail toggle.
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
    property bool audienceAssigned: false
    property bool stageAssigned: false
    property bool rightRailVisible: true

    signal modeRequested(string mode)
    signal templatesRequested()
    signal outputsRequested()
    signal rightRailToggled()
    signal searchLeft()
    signal songEditRequested(string songId)
    signal showRequested()

    // An output's on/off pill (#422), like ProPresenter's Audience and Stage buttons. Green
    // while it's on a display, amber and "Off" while turned off, plain while it's waiting for one.
    component OutputToggle: AbstractButton {
        id: pill
        required property string role
        required property string title
        required property bool assigned
        property string shortcutText: ""
        readonly property bool off: OutputController.turnedOff.includes(role)
        readonly property bool toned: off || assigned
        readonly property color tone: off ? Theme.warning : Theme.success

        objectName: role + "OutputToggle"
        text: off ? title + " Off" : title
        focusPolicy: Qt.NoFocus
        hoverEnabled: true
        implicitWidth: pillRow.implicitWidth + Theme.sm * 2
        implicitHeight: 24
        padding: 0
        onClicked: OutputController.toggle(role)

        contentItem: Item {
            implicitWidth: pillRow.implicitWidth
            implicitHeight: pillRow.implicitHeight

            RowLayout {
                id: pillRow
                anchors.centerIn: parent
                spacing: Theme.xs + 1

                Rectangle {
                    Layout.preferredWidth: 6
                    Layout.preferredHeight: 6
                    radius: Theme.radiusPill
                    color: pill.toned ? pill.tone : Theme.textSecondary
                }

                Text {
                    text: pill.text
                    font: Theme.fontCaption
                    color: pill.toned ? pill.tone : (pill.hovered ? Theme.textPrimary : Theme.textSecondary)
                }
            }
        }

        background: Rectangle {
            radius: Theme.radiusPill
            color: {
                if (pill.toned) {
                    if (pill.down)
                        return Qt.alpha(pill.tone, 0.30)
                    return Qt.alpha(pill.tone, pill.hovered ? 0.25 : 0.18)
                }
                if (pill.down)
                    return Theme.bgSurfacePressed
                return pill.hovered ? Theme.bgSurfaceHover : Theme.bgSurface
            }
            border.width: 1
            border.color: pill.toned ? Qt.alpha(pill.tone, pill.hovered ? 0.55 : 0.35)
                                     : (pill.hovered ? Theme.borderStrong : Theme.borderDefault)

            Behavior on color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }
        }

        VTooltip {
            visible: pill.hovered
            text: pill.off ? pill.title + " is off, showing black. Click to turn it on."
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

            OutputToggle {
                role: "audience"
                title: "Audience"
                assigned: toolbar.audienceAssigned
                shortcutText: "\u21E7\u23181"
            }

            OutputToggle {
                role: "stage"
                title: "Stage"
                assigned: toolbar.stageAssigned
                shortcutText: "\u21E7\u23182"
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
