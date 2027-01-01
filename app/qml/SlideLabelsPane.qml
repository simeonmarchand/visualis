pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The Labels pane in Settings (#405), modeled on ProPresenter's Slide Labels and laid out like
// GroupsPane. It lists the labels that mark slides for the operator, each with an optional color. A new
// name or color shows on every slide with the label. Deleting a label changes no song, and its slides
// keep the name they stored.
ColumnLayout {
    id: pane
    objectName: "slideLabelsPane"
    spacing: Theme.md

    VColorDialog {
        id: colorDialog
        objectName: "slideLabelColorDialog"
        property string labelId: ""
        // As in GroupsPane, clicking OK without choosing a color leaves the label without a color.
        property color placeholder: "transparent"
        onAccepted: {
            if (selectedColor.toString() !== placeholder.toString())
                SlideLabels.setColor(labelId, selectedColor.toString())
        }
    }

    // The operator was choosing the color for a label in the library that was open before.
    Connections {
        target: SongLibrary
        function onLibraryChanged() {
            colorDialog.cancelIfOpen()
            rowMenu.dismiss()
        }
    }

    VMenu {
        id: rowMenu
        objectName: "slideLabelMenu"
        property string labelId: ""
        readonly property int row: SlideLabels.entries.findIndex(label => label.id === labelId)
        readonly property string color: SlideLabels.entries[row]?.color ?? ""

        VMenuItem {
            objectName: "renameSlideLabel"
            text: "Rename"
            onTriggered: pane.rename(rowMenu.row)
        }
        VMenuItem {
            objectName: "colorSlideLabel"
            text: "Color…"
            onTriggered: pane.chooseColor(rowMenu.labelId, rowMenu.color)
        }
        VMenuItem {
            objectName: "clearSlideLabelColor"
            text: "Remove Color"
            enabled: rowMenu.color !== ""
            onTriggered: SlideLabels.setColor(rowMenu.labelId, "")
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "moveSlideLabelUp"
            text: "Move Up"
            enabled: rowMenu.row > 0
            onTriggered: SlideLabels.move(rowMenu.labelId, -1)
        }
        VMenuItem {
            objectName: "moveSlideLabelDown"
            text: "Move Down"
            enabled: rowMenu.row >= 0 && rowMenu.row < SlideLabels.count - 1
            onTriggered: SlideLabels.move(rowMenu.labelId, 1)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "deleteSlideLabel"
            text: "Delete"
            onTriggered: pane.remove(rowMenu.labelId)
        }
    }
    VMenu {
        id: spaceMenu
        objectName: "slideLabelSpaceMenu"
        VMenuItem {
            objectName: "addSlideLabelItem"
            text: "Add Label"
            onTriggered: pane.addLabel()
        }
    }

    // The rows' controls and their right-click menu use these.
    function rename(row: int) {
        list.positionViewAtIndex(row, ListView.Contain)
        const label = list.itemAtIndex(row) as LabelRow
        label?.editName()
    }
    function chooseColor(labelId: string, color: string) {
        colorDialog.labelId = labelId
        colorDialog.placeholder = color !== "" ? "transparent" : Theme.groupNone
        colorDialog.selectedColor = color !== "" ? color : Theme.groupNone
        colorDialog.open()
    }
    function remove(labelId: string) {
        // The focus can still be in a name field. Saving it first keeps the removed row from reporting its name later.
        pane.forceActiveFocus()
        SlideLabels.remove(labelId)
    }

    component LabelRow: Item {
        property TextField nameEdit
        function editName() {
            nameEdit.forceActiveFocus()
            nameEdit.selectAll()
        }
    }

    function addLabel() {
        if (SlideLabels.add())
            list.positionViewAtEnd()
    }

    Label {
        Layout.fillWidth: true
        text: "Labels mark slides for you in Show and Edit. They never show on an output. Set one from a slide's right-click menu."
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
            text: "Label name"
            font: Theme.fontCaption
            color: Theme.textSecondary
        }
    }

    ListView {
        id: list
        objectName: "slideLabelListView"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        model: SlideLabels
        spacing: Theme.xs
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: VScrollBar {}

        // This is behind the rows, so it covers only the empty space.
        MenuTarget {
            parent: list
            anchors.fill: parent
            z: -1
            key: "space:slideLabels"
            menuFor: () => spaceMenu
        }

        delegate: LabelRow {
            id: row
            required property int index
            required property string labelId
            required property string name
            required property string color
            width: ListView.view.width - Theme.md
            height: controls.implicitHeight
            nameEdit: nameField

            RowLayout {
                id: controls
                anchors.fill: parent
                spacing: Theme.sm

                VColorSwatch {
                    objectName: "slideLabelColor" + row.index
                    color: row.color !== "" ? row.color : "transparent"
                    tooltipText: row.color !== "" ? "Color of " + row.name : row.name + " has no color. Click to choose one."
                    onClicked: pane.chooseColor(row.labelId, row.color)
                }
                TextField {
                    id: nameField
                    objectName: "slideLabelName" + row.index
                    Layout.fillWidth: true
                    text: row.name
                    maximumLength: SlideLabels.maxNameLength
                    // After an edit, the field always shows the stored name. It stays bound to the name, because
                    // this row can remain when another library opens. Every library's built-in labels have the
                    // same ids.
                    onEditingFinished: {
                        if (text !== row.name)
                            SlideLabels.setName(row.labelId, text)
                        text = Qt.binding(() => row.name)
                    }
                }
                VIconButton {
                    objectName: "slideLabelClearColor" + row.index
                    iconName: "x"
                    tooltipText: "Remove the color of " + row.name
                    enabled: row.color !== ""
                    onClicked: SlideLabels.setColor(row.labelId, "")
                }
                VIconButton {
                    objectName: "slideLabelUp" + row.index
                    iconName: "arrow-up"
                    tooltipText: "Move " + row.name + " up"
                    enabled: row.index > 0
                    onClicked: SlideLabels.move(row.labelId, -1)
                }
                VIconButton {
                    objectName: "slideLabelDown" + row.index
                    iconName: "arrow-down"
                    tooltipText: "Move " + row.name + " down"
                    enabled: row.index < list.count - 1
                    onClicked: SlideLabels.move(row.labelId, 1)
                }
                VIconButton {
                    objectName: "slideLabelRemove" + row.index
                    iconName: "trash"
                    tooltipText: "Delete " + row.name + ". Slides that have it keep its name."
                    onClicked: pane.remove(row.labelId)
                }
            }

            MenuTarget {
                anchors.fill: parent
                key: "slideLabel:" + row.labelId
                menuFor: () => {
                    rowMenu.labelId = row.labelId
                    return rowMenu
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.md

        VButton {
            objectName: "addSlideLabel"
            text: "Add Label"
            iconName: "plus"
            onClicked: pane.addLabel()
        }
        Label {
            objectName: "slideLabelListReport"
            Layout.fillWidth: true
            text: SlideLabels.report
            font: Theme.fontCaption
            color: Theme.danger
            wrapMode: Text.WordWrap
        }
    }
}
