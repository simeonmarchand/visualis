pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Settings (⌘,, #260): what's set up once and then left alone, out of the operator window.
// Each tab opens the existing dialogs over this window. Nothing here changes the live output.
Window {
    id: settingsWindow
    objectName: "settingsWindow"
    title: "Settings"
    width: 640
    height: 480
    minimumWidth: 560
    minimumHeight: 400
    color: Theme.bgWindow
    // Its own window, not one tied to the operator window: either can be in front.
    transientParent: null

    PlanningCenterDialog { id: pcoDialog }
    PlanPickerDialog { id: planPicker }
    BiblesDialog { id: biblesDialog }

    // A tab's title, a status badge beside it, and what it explains.
    component Page: ColumnLayout {
        id: page
        property string title: ""
        property alias badge: badgeSlot.data
        property string description: ""
        default property alias body: bodyColumn.data
        spacing: Theme.md

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Label {
                text: page.title
                font: Theme.fontTitle
                color: Theme.textPrimary
                Layout.fillWidth: true
            }
            RowLayout { id: badgeSlot }
        }
        Label {
            Layout.fillWidth: true
            text: page.description
            font: Theme.fontCaption
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
        RowLayout {
            id: bodyColumn
            spacing: Theme.sm
        }
        Item { Layout.fillHeight: true }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.lg
        spacing: Theme.lg

        VSegmentedControl {
            id: tabs
            objectName: "settingsTabs"
            Layout.alignment: Qt.AlignHCenter
            model: ["Planning Center", "Bibles"]
            segmentFocusPolicy: Qt.NoFocus
            onActivated: index => currentIndex = index
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex

            Page {
                title: "Planning Center"
                description: "Sign in with the church's Planning Center account to import its service plans."
                badge: VBadge {
                    tone: PlanningCenter.signedIn ? "success" : "neutral"
                    showDot: PlanningCenter.signedIn
                    text: PlanningCenter.signedIn
                          ? (PlanningCenter.organization !== "" ? PlanningCenter.organization : "Signed in")
                          : "Signed out"
                }

                VButton {
                    objectName: "planningCenterButton"
                    text: PlanningCenter.signedIn ? "Account…" : "Sign in…"
                    variant: "secondary"
                    onClicked: pcoDialog.open()
                }
                VButton {
                    objectName: "importPlanButton"
                    text: "Import plan…"
                    iconName: "cloud-download"
                    variant: "primary"
                    visible: PlanningCenter.signedIn
                    onClicked: planPicker.open()
                }
            }

            Page {
                title: "Bibles"
                description: "The translations the church may use, the default for new readings, and the Bible providers' keys."
                badge: VBadge {
                    tone: "neutral"
                    text: BibleLibrary.defaultTranslation
                }

                VButton {
                    objectName: "biblesButton"
                    text: "Translations and keys…"
                    variant: "secondary"
                    onClicked: biblesDialog.open()
                }
            }
        }
    }
}
