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
    signal editStageRequested()

    // For the menus of the stage strips at the bottom of the rail (#572).
    readonly property alias addTimerButton: addStageTimer
    readonly property alias addMessageButton: addStageMessage

    component SettingsCard: Rectangle {
        id: card
        default property alias body: cardColumn.data
        property string title: ""
        property string iconName: ""
        property alias headerExtra: headerExtraRow.data
        property VMenu menu: null   // for a right-click anywhere on the card except on a row with its own menu (#572)

        Layout.fillWidth: true
        implicitWidth: Math.max(200, cardColumn.implicitWidth + Theme.md * 2)
        implicitHeight: cardWrapper.implicitHeight + Theme.md * 2
        radius: Theme.radiusMd
        color: Theme.bgSurface
        border.width: 1
        border.color: Theme.borderSubtle

        // Under the card's content, so a row in the card gets a click first.
        MenuTarget {
            anchors.fill: parent
            key: "card:" + card.title
            markRadius: card.radius
            menuFor: () => card.menu
        }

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

    QtObject {
        readonly property VMenu background: VMenu {
            id: backgroundMenu
            objectName: "backgroundMenu"

            ButtonItem { objectName: "backgroundMenuChoose"; button: chooseBackground }
            VMenuSeparator {}
            // The controls that the card shows for a video, and the pause button of a still in a playlist (#574).
            ButtonItem {
                objectName: "backgroundMenuPause"
                button: transport.playButton
                applies: transport.visible
                about: LiveState.backgroundId
                label: transport.playButton.tooltipText
            }
            ButtonItem {
                objectName: "backgroundMenuPauseStill"
                button: nextFile.pauseButton
                applies: nextFile.visible && nextFile.isStill
                about: LiveState.backgroundId
                label: nextFile.pauseButton.tooltipText
            }
            ButtonItem {
                objectName: "backgroundMenuMute"
                button: transport.muteButton
                applies: transport.visible
                about: LiveState.backgroundId
                label: BackgroundPlayer.muted ? "Unmute" : "Mute"
            }
            ButtonItem {
                objectName: "backgroundMenuLoop"
                button: transport.loopButton
                applies: transport.visible
                about: BackgroundPlayer.showingId   // the button's file, which is not the live one until that is on screen
                label: transport.loopButton.active ? "Play Once" : "Loop"
            }
            VMenuSeparator {}
            ButtonItem {
                objectName: "backgroundMenuShow"
                button: showBackground
                applies: LiveState.backgroundCleared
                about: LiveState.backgroundId
            }
            ButtonItem {
                objectName: "backgroundMenuFade"
                button: fadeBackground
                about: LiveState.backgroundCleared ? LiveState.backgroundId : ""   // Fade Out is for any background
            }
            ButtonItem { objectName: "backgroundMenuNone"; button: noBackground }
        }
    }

    // The menu of a card with a saved list (#572). It does what the card's + button does.
    component AddMenu: VMenu {
        id: addMenu
        required property VIconButton button
        objectName: button.objectName + "Menu"
        ButtonItem {
            objectName: addMenu.objectName + "Item"
            button: addMenu.button
            label: addMenu.button.tooltipText + "…"
        }
    }
    QtObject {
        readonly property VMenu timers: AddMenu { id: addTimerMenu; button: addStageTimer }
        readonly property VMenu props: AddMenu { id: addPropMenu; button: addProp }
        readonly property VMenu messages: AddMenu { id: addMessageMenu; button: addStageMessage }
        readonly property VMenu macros: AddMenu { id: addMacroMenu; button: addMacro }

        // Edit Stage… comes first, because a layout changes the stage at once.
        readonly property VMenu layouts: VMenu {
            id: stageLayoutMenu
            objectName: "stageLayoutMenu"

            VMenuItem {
                objectName: "stageLayoutEdit"
                text: "Edit Stage…"
                onTriggered: settings.editStageRequested()
            }
            VMenuSeparator {}
            Repeater {
                model: TemplateLibrary.stageEntries
                delegate: VMenuItem {
                    required property var modelData
                    required property int index
                    objectName: "stageLayout" + index
                    text: modelData.name
                    inChoiceList: true
                    chosen: modelData.id === StageLayout.drawnId
                    onTriggered: StageLayout.choose(modelData.id)
                }
            }
        }
    }

    // Background & Templates
    SettingsCard {
        objectName: "backgroundCard"
        menu: backgroundMenu
        title: "Background"
        iconName: "image"
        headerExtra: Label {
            objectName: "backgroundStatus"
            text: BackgroundPlayer.status
            font: Theme.fontCaption
            color: Theme.textSecondary
            elide: Text.ElideRight
            Layout.maximumWidth: 140
        }

        Flow {
            Layout.fillWidth: true
            spacing: Theme.xs + 2

            VButton {
                id: chooseBackground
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
                id: noBackground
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
                id: showBackground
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
                id: fadeBackground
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
            id: transport
            Layout.fillWidth: true
            visible: BackgroundPlayer.hasTransport
            player: BackgroundPlayer
        }
        BackgroundNext {
            id: nextFile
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
        objectName: "stageLayoutCard"
        menu: stageLayoutMenu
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
        objectName: "stageTimersCard"
        menu: addTimerMenu
        title: "Stage Timers"
        iconName: "clock"
        headerExtra: VIconButton {
            id: addStageTimer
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
        objectName: "propsCard"
        menu: addPropMenu
        title: "Props"
        iconName: "image"
        headerExtra: VIconButton {
            id: addProp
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
        objectName: "stageMessagesCard"
        menu: addMessageMenu
        title: "Stage Messages"
        iconName: "edit-stage"
        headerExtra: VIconButton {
            id: addStageMessage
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
        objectName: "macrosCard"
        menu: addMacroMenu
        title: "Macros"
        iconName: "layers"
        headerExtra: VIconButton {
            id: addMacro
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
