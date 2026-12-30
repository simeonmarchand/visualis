pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The live background, stage layout switcher (#396), props (#376), stage messages (#373), macros (#428), and Templates…. The rail
// keeps these for use during a service. Displays and Still scaling are set up once per room, so they
// are in Settings (#261), as are Planning Center and Bibles (#260).
// The background alert is in the banners above the panes, so collapsing the rail never hides it.
ColumnLayout {
    id: settings
    spacing: Theme.md

    signal templatesRequested()

    component SettingsCard: Rectangle {
        id: card
        default property alias body: cardColumn.data
        property string title: ""
        property string iconName: ""
        property alias headerExtra: headerExtraRow.data

        Layout.fillWidth: true
        implicitWidth: Math.max(200, cardColumn.implicitWidth + Theme.md * 2)
        implicitHeight: cardWrapper.implicitHeight + Theme.md * 2
        radius: Theme.radiusMd
        color: Theme.bgSurface
        border.width: 1
        border.color: Theme.borderSubtle

        ColumnLayout {
            id: cardWrapper
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.md
            spacing: Theme.sm

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.xs + 2

                VIcon {
                    visible: card.iconName !== ""
                    name: card.iconName
                    size: 13
                    color: Theme.textTertiary
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    text: card.title
                    font: Theme.fontSection
                    color: Theme.textSecondary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                }

                RowLayout {
                    id: headerExtraRow
                    spacing: Theme.xs
                }
            }

            ColumnLayout {
                id: cardColumn
                Layout.fillWidth: true
                spacing: Theme.sm
            }
        }
    }

    QtObject {
        readonly property BackgroundPicker picker: BackgroundPicker {
            id: backgroundPicker
            objectName: "backgroundPicker"
            parent: settings.Overlay.overlay ? settings.Overlay.overlay : settings
            anchors.centerIn: parent
            margins: Theme.sm
            currentId: LiveState.backgroundId
            // With the live item's template's background transition.
            onChosen: id => LiveState.pickBackground(id)
        }
    }

    // Background & Templates
    SettingsCard {
        title: "Background"
        iconName: "image"
        headerExtra: Label {
            objectName: "backgroundStatus"
            text: BackgroundPlayer.status
            font: Theme.fontCaption
            color: Theme.textSecondary
            elide: Text.ElideRight
            Layout.maximumWidth: 160   // room for "Downloading from iCloud"
        }

        Flow {
            Layout.fillWidth: true
            spacing: Theme.xs + 2

            VButton {
                objectName: "chooseBackground"
                text: "Choose…"
                iconName: "image"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                enabled: SongLibrary.error === ""
                onClicked: backgroundPicker.open()
            }
            VButton {
                text: "None"
                variant: "ghost"
                compact: true
                focusPolicy: Qt.NoFocus
                enabled: LiveState.backgroundId !== ""
                onClicked: LiveState.pickBackground("")
            }
            // The buttons for the playlist's previous and next file (#423). They come before Show, which goes
            // away when a step brings back a cleared background, so they stay under the mouse for a second
            // click.
            Row {
                objectName: "backgroundSteps"
                visible: BackgroundSequence.canStep

                VIconButton {
                    objectName: "backgroundPrevious"
                    iconName: "skip-back"
                    tooltipText: "Previous in the playlist"
                    Accessible.name: tooltipText
                    shortcutText: "\u2318\u2190"
                    focusPolicy: Qt.NoFocus
                    onClicked: Commands.run("prev_background")
                }
                VIconButton {
                    objectName: "backgroundNextFile"
                    iconName: "skip-forward"
                    tooltipText: "Next in the playlist"
                    Accessible.name: tooltipText
                    shortcutText: "\u2318\u2192"
                    focusPolicy: Qt.NoFocus
                    onClicked: Commands.run("next_background")
                }
            }
            VButton {
                objectName: "showBackground"
                text: "Show"
                iconName: "eye"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                visible: LiveState.backgroundCleared
                onClicked: Commands.run("show_background")
            }
            // Fades even when the template's background transition is a cut (#361).
            VButton {
                objectName: "backgroundFade"
                text: LiveState.backgroundCleared ? "Fade In" : "Fade Out"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                enabled: LiveState.backgroundId !== ""
                onClicked: Commands.run("fade_background")
            }
        }

        BackgroundTransport {
            Layout.fillWidth: true
            visible: BackgroundPlayer.hasTransport
            player: BackgroundPlayer
        }
        BackgroundNext {
            Layout.fillWidth: true
            visible: BackgroundSequence.active
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.borderSubtle
        }

        VButton {
            objectName: "templatesButton"
            Layout.fillWidth: true
            text: "Templates…"
            iconName: "palette"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            onClicked: settings.templatesRequested()
        }
    }

    // Switch the active stage display's layout during a service (#396).
    SettingsCard {
        title: "Stage Layout"
        iconName: "monitor"
        headerExtra: Label {
            objectName: "railStageLayoutStatus"
            readonly property bool stageOff: OutputController.turnedOff.includes("stage")
            readonly property bool stageOnDisplay: OutputController.onDisplay.includes("stage")
            text: stageOff ? "Off" : stageOnDisplay ? "On display" : ""
            visible: text !== ""
            font: Theme.fontCaption
            color: stageOff ? Theme.warning : Theme.textSecondary
        }

        VComboBox {
            id: stageLayoutChoice
            objectName: "railStageLayoutChoice"
            Layout.fillWidth: true
            focusPolicy: Qt.NoFocus   // arrow keys and Space belong to the slides
            model: TemplateLibrary.stageEntries
            textRole: "name"
            valueRole: "id"
            currentIndex: drawnIndex()
            // Reads stageEntries and count so it re-evaluates on renames as well as adds/removes.
            function drawnIndex(): int {
                const entries = TemplateLibrary.stageEntries
                return entries.length > 0 && count > 0 ? indexOfValue(StageLayout.drawnId) : -1
            }
            onActivated: {
                StageLayout.choose(currentValue)
                currentIndex = Qt.binding(stageLayoutChoice.drawnIndex)
            }
        }

        Label {
            objectName: "railStageLayoutProblem"
            Layout.fillWidth: true
            visible: text !== ""
            text: StageLayout.problem
            color: Theme.warning
            font: Theme.fontCaption
            wrapMode: Text.WordWrap
        }
    }

    SettingsCard {
        title: "Stage Timers"
        iconName: "clock"
        headerExtra: VIconButton {
            objectName: "addStageTimer"
            iconName: "plus"
            tooltipText: "New stage timer"
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === ""
            onClicked: stageTimerList.addTimer()
        }

        StageTimerList {
            id: stageTimerList
            Layout.fillWidth: true
        }
    }

    SettingsCard {
        title: "Props"
        iconName: "image"
        headerExtra: VIconButton {
            objectName: "addProp"
            iconName: "plus"
            tooltipText: "New prop"
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === ""
            onClicked: propList.addProp()
        }

        PropList {
            id: propList
            Layout.fillWidth: true
        }
    }

    SettingsCard {
        title: "Stage Messages"
        iconName: "edit-stage"
        headerExtra: VIconButton {
            objectName: "addStageMessage"
            iconName: "plus"
            tooltipText: "New stage message"
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === ""
            onClicked: stageMessageList.addMessage()
        }

        StageMessageList {
            id: stageMessageList
            Layout.fillWidth: true
        }
    }

    SettingsCard {
        title: "Macros"
        iconName: "layers"
        headerExtra: VIconButton {
            objectName: "addMacro"
            iconName: "plus"
            tooltipText: "New macro"
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === ""
            onClicked: macroList.addMacro()
        }

        MacroList {
            id: macroList
            Layout.fillWidth: true
        }
    }
}
