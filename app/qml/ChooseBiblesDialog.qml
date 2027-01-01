pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The operator ticks the API.Bible translations that the church uses (#208). ApiBibleChooser fetches the list with
// the church's key and stores the ticks. Save registers the ticked translations.
VDialog {
    id: dialog
    objectName: "chooseBiblesDialog"
    title: "Choose translations"
    iconName: "file-text"
    preferredWidth: 620

    onAboutToShow: {
        searchField.text = ""
        ApiBibleChooser.load()
    }
    onClosed: ApiBibleChooser.cancel()

    contentItem: ColumnLayout {
        spacing: Theme.md

        VCallout {
            objectName: "chooseBiblesProblem"
            Layout.fillWidth: true
            visible: ApiBibleChooser.problem !== ""
            icon: "alert-triangle"
            text: ApiBibleChooser.problem
        }

        VSearchField {
            id: searchField
            objectName: "chooseBiblesSearch"
            Layout.fillWidth: true
            placeholderText: "Search by name or abbreviation"
            onTextChanged: {
                list.keptY = 0
                ApiBibleChooser.search = text
            }
            onCleared: text = ""
        }

        ListView {
            id: list
            objectName: "chooseBiblesList"
            Layout.fillWidth: true
            Layout.preferredHeight: 360
            clip: true
            spacing: Theme.xs
            reuseItems: false
            ScrollBar.vertical: VScrollBar {}
            model: ApiBibleChooser.bibles

            delegate: ColumnLayout {
                id: row
                required property var modelData
                width: ListView.view.width - Theme.md
                spacing: 0

                VCheckBox {
                    objectName: "chooseBible" + row.modelData.id
                    Layout.fillWidth: true
                    text: row.modelData.abbrev + "  " + row.modelData.name
                    checked: row.modelData.chosen
                    enabled: row.modelData.problem === ""
                    onToggled: {
                        list.keptY = list.contentY
                        ApiBibleChooser.setChosen(row.modelData.id, checked)
                    }
                }
                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 28
                    visible: text !== ""
                    text: row.modelData.problem !== "" ? row.modelData.problem : row.modelData.notice
                    textFormat: Text.PlainText
                    font: Theme.fontCaption
                    color: Theme.textTertiary
                    elide: Text.ElideRight
                    maximumLineCount: 1
                }
            }

            // Each tick creates a new list, which would scroll back to the top.
            property real keptY: 0
            onModelChanged: contentY = Math.min(keptY, Math.max(0, contentHeight - height))

            Label {
                anchors.centerIn: parent
                visible: list.count === 0 && (ApiBibleChooser.problem === "" || searchField.text !== "")
                text: ApiBibleChooser.loading ? "Getting the list from API.Bible…" : "No translation matches."
                font: Theme.fontBody
                color: Theme.textTertiary
            }
        }

        UsageCallout {
            readonly property var removal: ApiBibleChooser.removal
            readonly property string removed: (removal.names ?? []).join(", ")
            readonly property string alsoDefault: removal.isDefault
                ? " " + BibleLibrary.standardTranslation + " becomes the default translation." : ""
            objectName: "chooseBiblesRemoval"
            Layout.fillWidth: true
            visible: removed !== ""
            users: removal.users ?? []
            unchecked: removal.unchecked ?? false
            consequence: "Its readings will show " + BibleLibrary.fallbackTranslation + " instead of " + removed + "." + alsoDefault
            unusedText: "Saving removes " + removed + " and its text from this library." + alsoDefault
        }
    }

    footer: VDialogFooter {
        VButton {
            objectName: "chooseBiblesCancel"
            text: "Cancel"
            variant: "secondary"
            onClicked: dialog.reject()
        }

        Item { Layout.fillWidth: true }

        VButton {
            objectName: "chooseBiblesSave"
            text: "Save"
            enabled: ApiBibleChooser.edited
            onClicked: {
                if (ApiBibleChooser.apply())
                    dialog.close()
            }
        }
    }
}
