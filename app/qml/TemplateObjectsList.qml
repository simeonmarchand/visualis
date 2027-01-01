pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Theme mode's Objects list (#522), built like Edit mode's. It has one row per box of the template
// in drawing order, and later rows draw on top. A click selects a box, a double-click renames it,
// and a drag moves it in the list. A stage template's rows also have an eye button, which hides the
// box from the stage or shows it again. The list holds no state. TemplateList passes in
// TemplateEditor's regions and makes each change there.
Rectangle {
    id: list
    objectName: "templateObjects"

    // TemplateEditor.regions, one {id, name, source, hidden, ...} map per box.
    property var regions: []
    property string selectedId
    property bool editable: true
    // Whether a box can be hidden. Only a stage template's boxes can.
    property bool canHide: false
    property alias headerActions: header.actions
    // The longest name TemplateEditor saves.
    property int maxNameLength: 200

    // Takes a box's id and returns its right-click menu.
    required property var boxMenuFor
    // Returns the right-click menu of the space below the boxes.
    required property var spaceMenuFor

    signal picked(string id)
    signal renamed(string id, string name)
    signal moved(string id, int by)
    signal hiddenToggled(string id, bool hidden)

    readonly property int rowHeight: 30   // VObjectRow's height
    readonly property bool allHidden: regions.length > 0 && regions.every(r => r.hidden)

    color: Theme.bgWindow

    // Opens the name of a box for typing, in its row.
    function startRename(id: string) {
        const index = list.regions.findIndex(r => r.id === id)
        rows.positionViewAtIndex(index, ListView.Contain)
        const row = rows.itemAtIndex(index) as BoxRow
        row?.startRename()
    }

    // The icon for the source a box shows.
    function iconFor(source: string): string {
        switch (source) {
        case "clock":
        case "timer":
        case "video_time_left":
        case "item_time": return "clock"
        case "current_slide_image":
        case "next_slide_image": return "image"
        case "audience_output": return "monitor"
        case "notes":
        case "next_slide_notes": return "file-text"
        case "group_name":
        case "next_slide_group":
        case "next_arrangement_group": return "layers"
        default: return "type"
        }
    }

    component BoxRow: VObjectRow {
        function startRename() {}
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        VObjectsHeader {
            id: header
            Layout.fillWidth: true
        }

        Label {
            objectName: "templateObjectsAllHidden"
            Layout.fillWidth: true
            Layout.margins: Theme.sm
            visible: list.allHidden
            text: "Every box is hidden, so the stage shows only its background."
            wrapMode: Text.WordWrap
            color: Theme.warning
        }

        ListView {
            id: rows
            objectName: "templateObjectsList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            // The model is the row count, not `regions`. `regions` is a new list after every edit,
            // and a new model would rebuild the rows and cancel a double-click or drag under way.
            model: list.regions.length
            ScrollBar.vertical: VScrollBar {}

            MenuTarget {
                parent: rows
                anchors.fill: parent
                z: -1
                key: "templateBoxes"
                menuFor: () => list.spaceMenuFor()
                markRadius: 0
            }

            delegate: BoxRow {
                id: row
                required property int index
                readonly property var region: list.regions[index] ?? {id: "", name: "", source: "", hidden: false}
                property bool renaming: false
                // The box being renamed, kept from the double-click: an undo from the menu bar can
                // reorder the rows while the field is open.
                property string renamingId
                function startRename() {
                    nameEdit.text = region.name
                    renamingId = region.id
                    renaming = true
                    nameEdit.forceActiveFocus()
                    nameEdit.selectAll()
                }
                // Saves the name being typed to the box it was typed for.
                function finishRename() {
                    if (!renaming)
                        return
                    renaming = false
                    list.renamed(renamingId, nameEdit.text)
                }
                // Another box moved into this row while its name was open: save the name, so the
                // field doesn't sit on the other box's row. After the regions binding settles, since
                // the save changes the regions again.
                onRegionChanged: {
                    if (renaming && region.id !== renamingId)
                        Qt.callLater(finishRename)
                }
                // How far a drag has moved the row, in pixels.
                property real dragDy: 0

                objectName: "templateObject_" + region.id
                width: rows.width
                z: drag.active ? 1 : 0
                transform: Translate { y: row.dragDy }
                iconName: list.iconFor(region.source)
                text: region.name
                chosen: region.id === list.selectedId
                dimmed: region.hidden
                textVisible: !renaming
                trailing: [
                    TextField {
                        id: nameEdit
                        objectName: "templateObjectRename_" + row.region.id
                        Layout.fillWidth: true
                        visible: row.renaming
                        font: Theme.fontBody
                        maximumLength: list.maxNameLength
                        onEditingFinished: row.finishRename()
                        Keys.onEscapePressed: row.renaming = false
                    },
                    VIconButton {
                        objectName: "templateObjectVisibility_" + row.region.id
                        visible: list.canHide
                        enabled: list.editable
                        iconName: row.region.hidden ? "eye-off" : "eye"
                        iconSize: 14
                        restIconColor: row.chosen ? Theme.textOnAccent : Theme.textSecondary
                        tooltipText: row.region.hidden ? "Show on the stage" : "Hide on the stage"
                        onClicked: list.hiddenToggled(row.region.id, !row.region.hidden)
                    }
                ]

                TapHandler {
                    onTapped: list.picked(row.region.id)
                    onDoubleTapped: {
                        if (list.editable)
                            row.startRename()
                    }
                }
                MenuTarget {
                    anchors.fill: parent
                    enabled: !row.renaming
                    key: "box:" + row.region.id
                    menuFor: () => list.boxMenuFor(row.region.id)
                    markRadius: 0
                }
                // Drag a row up or down to move its box in the drawing order.
                DragHandler {
                    id: drag
                    enabled: list.editable && !row.renaming
                    target: null
                    xAxis.enabled: false
                    onTranslationChanged: {
                        if (active)
                            row.dragDy = translation.y
                    }
                    onActiveChanged: {
                        if (active)
                            return
                        // The number of rows the drag moved past, negative for up, clamped to the list.
                        const by = Math.max(-row.index, Math.min(list.regions.length - 1 - row.index,
                                                                 Math.round(row.dragDy / list.rowHeight)))
                        row.dragDy = 0
                        if (by !== 0)
                            list.moved(row.region.id, by)
                    }
                }
            }
        }
    }
}
