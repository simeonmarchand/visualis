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

    // The operator opened these for the list that was shown before. That was another library's list, or the
    // built-in list that was used until the library could be read.
    Connections {
        target: GroupLibrary
        function onModelReset() {
            colorDialog.cancelIfOpen()
            startOverDialog.close()
            rowMenu.dismiss()
        }
    }

    VMenu {
        id: rowMenu
        objectName: "groupPresetMenu"
        property int row: -1
        property string color: ""

        VMenuItem {
            objectName: "renameGroupPreset"
            text: "Rename"
            onTriggered: pane.rename(rowMenu.row)
        }
        VMenuItem {
            objectName: "colorGroupPreset"
            text: "Color…"
            onTriggered: pane.chooseColor(rowMenu.row, rowMenu.color)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "removeGroupPreset"
            text: "Remove"
            onTriggered: pane.remove(rowMenu.row)
        }
    }
    VMenu {
        id: spaceMenu
        objectName: "groupSpaceMenu"
        VMenuItem {
            objectName: "addGroupPresetItem"
            text: "Add Group"
            onTriggered: pane.addGroup()
        }
    }

    // The rows' controls and their right-click menu use these.
    function rename(row: int) {
        list.positionViewAtIndex(row, ListView.Contain)
        const group = list.itemAtIndex(row) as GroupRow
        group?.editName()
    }
    function chooseColor(row: int, color: string) {
        const shown = Theme.groupFill(color)
        colorDialog.row = row
        colorDialog.placeholder = color === "" ? shown : "transparent"
        colorDialog.selectedColor = shown
        colorDialog.open()
    }
    function remove(row: int) {
        // The focus can still be in a name or key field. Saving it first keeps the removed row from reporting its text
        // later.
        pane.forceActiveFocus()
        GroupLibrary.remove(row)
    }

    component GroupRow: Item {
        property TextField nameEdit
        function editName() {
            nameEdit.forceActiveFocus()
            nameEdit.selectAll()
        }
    }

    function addGroup() {
        if (GroupLibrary.add() >= 0)
            list.positionViewAtEnd()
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

        // This is behind the rows, so it covers only the empty space.
        MenuTarget {
            parent: list
            anchors.fill: parent
            z: -1
            key: "space:groups"
            menuFor: () => spaceMenu
        }

        delegate: GroupRow {
            id: row
            required property int index
            required property string name
            required property string color
            required property string hotKey
            width: ListView.view.width - Theme.md
            height: controls.implicitHeight
            nameEdit: nameField

            RowLayout {
                id: controls
                anchors.fill: parent
                spacing: Theme.sm

                VColorSwatch {
                    objectName: "groupPresetColor" + row.index
                    color: Theme.groupFill(row.color)
                    tooltipText: "Color for new " + row.name + " groups"
                    onClicked: pane.chooseColor(row.index, row.color)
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
                    onClicked: pane.remove(row.index)
                }
            }

            MenuTarget {
                anchors.fill: parent
                key: "groupPreset:" + row.index
                menuFor: () => {
                    rowMenu.row = row.index
                    rowMenu.color = row.color
                    return rowMenu
                }
            }
        }
    }

    // The groups above are then the built-in ones, and edits are refused (#610).
    ReadProblemCallout {
        objectName: "groupListReadProblem"
        visible: GroupLibrary.readProblem !== ""
        damaged: GroupLibrary.damaged
        message: "Your saved group list couldn't be read: " + GroupLibrary.readProblem
              + ". These are the built-in groups, not yours. They can't be changed until yours can be read. Nothing was saved over yours."
        onStartOver: startOverDialog.open()
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.md

        VButton {
            objectName: "addGroupPreset"
            text: "Add Group"
            iconName: "plus"
            onClicked: pane.addGroup()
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
