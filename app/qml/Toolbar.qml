pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The operator window's toolbar (spec §6.1): the mode buttons, the title of what the center
// shows, the outputs pill, Clear All and the right rail toggle.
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
    property int connectedOutputs: 0
    property bool rightRailVisible: true

    signal modeRequested(string mode)
    signal templatesRequested()
    signal outputsRequested()
    signal rightRailToggled()
    signal searchLeft()
    signal songEditRequested(string songId)
    signal showRequested()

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

            AbstractButton {
                id: outputStatusPill
                objectName: "outputStatusPill"
                readonly property bool outputsActive: toolbar.connectedOutputs > 0
                focusPolicy: Qt.NoFocus
                hoverEnabled: true
                implicitWidth: statusPillRow.implicitWidth + Theme.sm * 2
                implicitHeight: 24
                padding: 0
                onClicked: toolbar.outputsRequested()

                contentItem: Item {
                    implicitWidth: statusPillRow.implicitWidth
                    implicitHeight: statusPillRow.implicitHeight

                    RowLayout {
                        id: statusPillRow
                        anchors.centerIn: parent
                        spacing: Theme.xs + 1

                        Rectangle {
                            Layout.preferredWidth: 6
                            Layout.preferredHeight: 6
                            radius: Theme.radiusPill
                            color: outputStatusPill.outputsActive ? Theme.success : Theme.textSecondary
                        }

                        Text {
                            text: toolbar.connectedOutputs === 2 ? "2 Outputs On"
                                : (toolbar.connectedOutputs === 1 ? (toolbar.audienceAssigned ? "Audience On" : "Stage On")
                                : "Outputs Off")
                            font: Theme.fontCaption
                            color: outputStatusPill.outputsActive ? Theme.success
                                 : (outputStatusPill.hovered ? Theme.textPrimary : Theme.textSecondary)
                        }
                    }
                }

                background: Rectangle {
                    radius: Theme.radiusPill
                    color: {
                        if (outputStatusPill.outputsActive) {
                            if (outputStatusPill.down)
                                return Qt.rgba(Theme.success.r, Theme.success.g, Theme.success.b, 0.30)
                            return outputStatusPill.hovered
                                ? Qt.rgba(Theme.success.r, Theme.success.g, Theme.success.b, 0.25)
                                : Theme.successMuted
                        }
                        if (outputStatusPill.down)
                            return Theme.bgSurfacePressed
                        return outputStatusPill.hovered ? Theme.bgSurfaceHover : Theme.bgSurface
                    }
                    border.width: 1
                    border.color: outputStatusPill.outputsActive
                        ? Qt.rgba(Theme.success.r, Theme.success.g, Theme.success.b, outputStatusPill.hovered ? 0.55 : 0.35)
                        : (outputStatusPill.hovered ? Theme.borderStrong : Theme.borderDefault)

                    Behavior on color {
                        ColorAnimation {
                            duration: Theme.durationFast
                            easing.type: Theme.easingType
                        }
                    }
                }

                VTooltip {
                    visible: outputStatusPill.hovered
                    text: toolbar.connectedOutputs > 0
                        ? "External outputs active — click for Settings → Displays"
                        : "No external outputs assigned — click for Settings → Displays"
                }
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
