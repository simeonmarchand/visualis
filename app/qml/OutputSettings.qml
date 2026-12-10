pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The live background and Templates…: what the rail keeps for use during a service. Displays,
// the stage template and Still scaling are set up once per room, in Settings (#261), as are
// Planning Center and Bibles (#260).
// Designed for the right rail and standalone test instantiation (tst_outputs).
ColumnLayout {
    id: settings
    spacing: Theme.md

    // When hosted inside Main.qml, Main surfaces the background alert in the always-visible
    // top safety banner strip so collapsing the right rail never hides it.
    property bool showInlineAlerts: true
    readonly property bool dialogOpen: backgroundPicker.visible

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
            Layout.maximumWidth: 140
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
        }

        Label {
            objectName: settings.showInlineAlerts ? "backgroundAlert" : ""
            readonly property string message: LiveState.backgroundAlert !== "" ? LiveState.backgroundAlert : BackgroundPlayer.alert
            Layout.fillWidth: true
            visible: settings.showInlineAlerts && message !== ""
            text: message
            font: Theme.fontCaption
            color: Theme.cued
            wrapMode: Text.WordWrap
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
}
