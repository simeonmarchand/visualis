pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The Groups pane in Settings (#429), modeled on ProPresenter's. It lists the church's group
// names, each with the color that new groups with that name get and the letter that jumps to
// them with Shift. Songs already in the library keep their own colors.
ColumnLayout {
    id: pane
    objectName: "groupsPane"
    spacing: Theme.md

    VColorDialog {
        id: colorDialog
        objectName: "groupColorDialog"
        property int row: -1
        // An entry with no color opens on the placeholder gray. OK without choosing a color keeps
        // the entry without one instead of saving the gray.
        property color placeholder: "transparent"
        onAccepted: {
            // Compared as text: the dialog keeps its color in another spec, so colorEqual fails.
            if (selectedColor.toString() !== placeholder.toString())
                GroupLibrary.setColor(row, selectedColor.toString())
        }
    }

    StartOverDialog {
        id: startOverDialog
        replacement: "the whole group list with the built-in groups"
        onAccepted: GroupLibrary.startOver()
    }

    // The operator opened these for the list shown before: another library's, or the built-in one that stood in
    // until the library could be read.
    Connections {
        target: GroupLibrary
        function onModelReset() {
            colorDialog.cancelIfOpen()
            startOverDialog.close()
        }
    }

    Label {
        Layout.fillWidth: true
        text: "New groups in songs take their color from this list. While a song is live, Shift and a group's hot key jump to it; a group not in the list uses its first letter."
        font: Theme.fontCaption
        color: Theme.textTertiary
        wrapMode: Text.WordWrap
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.rightMargin: Theme.md
        spacing: Theme.sm

        Label {
            Layout.preferredWidth: 32
            text: "Color"
            font: Theme.fontCaption
            color: Theme.textSecondary
        }
        Label {
            Layout.fillWidth: true
            text: "Group name"
            font: Theme.fontCaption
            color: Theme.textSecondary
        }
        Label {
            Layout.preferredWidth: 56
            horizontalAlignment: Text.AlignHCenter
            text: "Hot key"
            font: Theme.fontCaption
            color: Theme.textSecondary
        }
        Item {
            Layout.preferredWidth: 28
        }
    }

    ListView {
        id: list
        objectName: "groupListView"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        model: GroupLibrary
        spacing: Theme.xs
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: VScrollBar {}

        delegate: RowLayout {
            id: row
            required property int index
            required property string name
            required property string color
            required property string hotKey
            width: ListView.view.width - Theme.md
            spacing: Theme.sm

            VColorSwatch {
                objectName: "groupPresetColor" + row.index
                color: Theme.groupFill(row.color)
                tooltipText: "Color for new " + row.name + " groups"
                onClicked: {
                    colorDialog.row = row.index
                    colorDialog.placeholder = row.color === "" ? color : "transparent"
                    colorDialog.selectedColor = color
                    colorDialog.open()
                }
            }
            TextField {
                id: nameField
                objectName: "groupPresetName" + row.index
                Layout.fillWidth: true
                text: row.name
                // The field always ends up showing the stored name. After a refused name, the
                // report gives the reason.
                onEditingFinished: {
                    if (text !== row.name)
                        GroupLibrary.setName(row.index, text)
                    text = row.name
                }
            }
            TextField {
                id: keyField
                objectName: "groupPresetKey" + row.index
                Layout.preferredWidth: 56
                horizontalAlignment: Text.AlignHCenter
                text: row.hotKey
                placeholderText: "None"
                maximumLength: 1
                validator: RegularExpressionValidator {
                    regularExpression: /[A-Za-z]?/
                }
                onEditingFinished: {
                    if (text.toUpperCase() !== row.hotKey)
                        GroupLibrary.setHotKey(row.index, text)
                    text = row.hotKey
                }
            }
            VIconButton {
                objectName: "groupPresetRemove" + row.index
                iconName: "trash"
                tooltipText: "Remove " + row.name
                // The click leaves the focus in a name or key field. Saving it first keeps the removed row
                // from reporting its text later.
                onClicked: {
                    forceActiveFocus()
                    GroupLibrary.remove(row.index)
                }
            }
        }
    }

    // The groups above are then the built-in ones, and edits are refused (#610).
    VCallout {
        objectName: "groupListReadProblem"
        Layout.fillWidth: true
        visible: GroupLibrary.readProblem !== ""
        tone: "danger"
        icon: "alert-triangle"
        text: "Your saved group list couldn't be read: " + GroupLibrary.readProblem
              + ". These are the built-in groups, not yours. They can't be changed until yours can be read. Nothing was saved over yours."
              + (GroupLibrary.damaged ? " Restoring an earlier backup of the library brings yours back (Settings > Backup). If no backup is good, start over." : "")

        VButton {
            objectName: "startOver"
            visible: GroupLibrary.damaged
            text: "Start Over…"
            onClicked: startOverDialog.open()
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.md

        VButton {
            objectName: "addGroupPreset"
            text: "Add Group"
            iconName: "plus"
            onClicked: {
                if (GroupLibrary.add() >= 0)
                    list.positionViewAtEnd()
            }
        }
        Label {
            objectName: "groupListReport"
            Layout.fillWidth: true
            text: GroupLibrary.report
            font: Theme.fontCaption
            color: Theme.danger
            wrapMode: Text.WordWrap
        }
    }
}
