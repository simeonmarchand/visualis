pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Settings → Groups (#429), as ProPresenter's: the church's group names, each with the color
// new groups of that name get and the letter Shift plus it jumps to. Songs already in the
// library keep their own colors.
ColumnLayout {
    id: pane
    objectName: "groupsPane"
    spacing: Theme.md

    VColorDialog {
        id: colorDialog
        property int row: -1
        onAccepted: GroupLibrary.setColor(row, selectedColor.toString())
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
        model: GroupLibrary.entries
        spacing: Theme.xs
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: VScrollBar {}

        delegate: RowLayout {
            id: row
            required property int index
            required property var modelData
            width: ListView.view.width - Theme.md
            spacing: Theme.sm

            VColorSwatch {
                objectName: "groupPresetColor" + row.index
                color: Theme.groupFill(row.modelData.color)
                tooltipText: "Color for new " + row.modelData.name + " groups"
                onClicked: {
                    colorDialog.row = row.index
                    colorDialog.selectedColor = color
                    colorDialog.open()
                }
            }
            TextField {
                id: nameField
                objectName: "groupPresetName" + row.index
                Layout.fillWidth: true
                text: row.modelData.name
                // A refused name goes back to the stored one; the report says why.
                onEditingFinished: {
                    if (text !== row.modelData.name && !GroupLibrary.setName(row.index, text))
                        text = row.modelData.name
                }
            }
            TextField {
                id: keyField
                objectName: "groupPresetKey" + row.index
                Layout.preferredWidth: 56
                horizontalAlignment: Text.AlignHCenter
                text: row.modelData.hotKey
                placeholderText: "None"
                maximumLength: 1
                validator: RegularExpressionValidator {
                    regularExpression: /[A-Za-z]?/
                }
                onEditingFinished: {
                    if (text.toUpperCase() !== row.modelData.hotKey && !GroupLibrary.setHotKey(row.index, text))
                        text = row.modelData.hotKey
                }
            }
            VIconButton {
                objectName: "groupPresetRemove" + row.index
                iconName: "trash"
                tooltipText: "Remove " + row.modelData.name
                onClicked: GroupLibrary.remove(row.index)
            }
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
