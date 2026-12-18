pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Theme mode's Objects list for a stage template (#522), like Edit mode's: a row per box, in
// drawing order (later rows draw on top). A click selects a box, a double-click renames it, a drag
// moves it in the list, and the eye hides it from the stage or shows it again. It owns no state:
// ThemeView passes TemplateEditor's regions and makes each change there.
Rectangle {
    id: list
    objectName: "stageObjects"

    // TemplateEditor.regions: {id, name, source, hidden, ...} per box.
    property var regions: []
    property string selectedId
    property bool editable: true

    signal picked(string id)
    signal renamed(string id, string name)
    signal moved(string id, int by)
    signal hiddenToggled(string id, bool hidden)

    readonly property int rowHeight: 30
    readonly property bool allHidden: regions.length > 0 && regions.every(r => r.hidden)

    color: Theme.bgWindow

    // A box's icon, by what it shows.
    function iconFor(source: string): string {
        switch (source) {
        case "clock": return "clock"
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

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 26
            color: Theme.bgPanel

            Label {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.leftMargin: Theme.sm + 2
                text: "Objects"
                font: Theme.fontSection
                color: Theme.textSecondary
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.borderSubtle
            }
        }

        Label {
            objectName: "stageObjectsAllHidden"
            Layout.fillWidth: true
            Layout.margins: Theme.sm
            visible: list.allHidden
            text: "Every box is hidden, so the stage shows only its background."
            wrapMode: Text.WordWrap
            color: Theme.warning
        }

        ListView {
            id: rows
            objectName: "stageObjectsList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            // By count, not by `regions`, which is a new list after every edit: the rows, and a
            // double-click or drag under way, stay.
            model: list.regions.length
            ScrollBar.vertical: VScrollBar {}

            delegate: Rectangle {
                id: row
                required property int index
                readonly property var region: list.regions[index] ?? {id: "", name: "", source: "", hidden: false}
                readonly property bool chosen: region.id === list.selectedId
                readonly property bool hidden: region.hidden ?? false
                property bool renaming: false
                // How far a drag has moved the row, in pixels.
                property real dragDy: 0

                objectName: "stageObject_" + region.id
                width: rows.width
                height: list.rowHeight
                z: drag.active ? 1 : 0
                color: chosen ? Theme.accent : (hover.hovered ? Theme.bgSurfaceHover : "transparent")
                transform: Translate { y: row.dragDy }

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.sm + 2
                    anchors.rightMargin: Theme.xs
                    spacing: Theme.sm

                    VIcon {
                        name: list.iconFor(row.region.source)
                        size: 14
                        color: row.chosen ? Theme.textOnAccent : Theme.textSecondary
                        opacity: row.hidden ? 0.5 : 1
                    }
                    Label {
                        objectName: "stageObjectName_" + row.region.id
                        Layout.fillWidth: true
                        visible: !row.renaming
                        text: row.region.name
                        font: Theme.fontBody
                        color: row.chosen ? Theme.textOnAccent : (row.hidden ? Theme.textTertiary : Theme.textPrimary)
                        elide: Text.ElideRight
                    }
                    TextField {
                        id: nameEdit
                        objectName: "stageObjectRename_" + row.region.id
                        Layout.fillWidth: true
                        visible: row.renaming
                        font: Theme.fontBody
                        onEditingFinished: {
                            if (!row.renaming)
                                return
                            row.renaming = false
                            list.renamed(row.region.id, text)
                        }
                        Keys.onEscapePressed: row.renaming = false
                    }
                    VIconButton {
                        objectName: "stageObjectVisibility_" + row.region.id
                        enabled: list.editable
                        iconName: row.hidden ? "eye-off" : "eye"
                        iconSize: 14
                        restIconColor: row.chosen ? Theme.textOnAccent : Theme.textSecondary
                        tooltipText: row.hidden ? "Show on the stage" : "Hide on the stage"
                        onClicked: list.hiddenToggled(row.region.id, !row.hidden)
                    }
                }

                HoverHandler { id: hover }
                TapHandler {
                    onTapped: list.picked(row.region.id)
                    onDoubleTapped: {
                        if (!list.editable)
                            return
                        nameEdit.text = row.region.name
                        row.renaming = true
                        nameEdit.forceActiveFocus()
                        nameEdit.selectAll()
                    }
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
                        // The rows it moved past, up (negative) or down, kept in the list.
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
