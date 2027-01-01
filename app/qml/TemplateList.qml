pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Theme mode's left pane (#554), laid out like Edit mode's SlideStrip. It has a collapsible section
// of templates for each kind. The selected template's boxes are in an Objects panel, which stays at
// the bottom.
Rectangle {
    id: list
    objectName: "templateListPane"
    color: Theme.bgPanel

    required property TemplateEditor editor
    property var regions: []   // editor.regions, read once per change

    // Takes a box's id and returns its right-click menu.
    required property var boxMenuFor
    required property VMenu spaceMenu   // of the space below the boxes

    // Applies what the user is typing elsewhere. Each change made here calls this first.
    signal beforeMutate()
    signal templatePicked(string templateId)
    signal templateAdded()
    signal renameRequested()   // for the open template
    signal deleteRequested(string note)
    signal boxPicked(string regionId)
    signal boxAdded()
    signal boxUsed()   // a box was added, moved, hidden or shown here, and is now the selected one
    signal boxRemoveRequested()

    // Scrolls the list to the selected stage template's row and shows as much of the section above
    // it as fits. It waits for the next frame's layout, because the pane has no height, or an old
    // one, when Theme mode has only just opened.
    function showStageSelection() {
        scrollsToStage = true
        list.Window.window.update()
    }

    property bool scrollsToStage: false
    Connections {
        target: list.Window.window
        enabled: list.scrollsToStage
        function onAfterAnimating() {   // after the layouts, before the frame is drawn
            list.scrollsToStage = false
            const row = stageSection.selectedRow()
            if (!row)
                return
            const rowBottom = row.mapToItem(sectionsColumn, 0, row.height).y
            const top = Math.max(stageSection.y, rowBottom - sectionsScroll.height)
            sectionsScroll.contentY = Math.max(0, Math.min(top, sectionsColumn.implicitHeight - sectionsScroll.height))
        }
    }

    function createTemplate(name: string, kind: string) {
        list.beforeMutate()
        if (list.editor.create(name, kind) !== "")
            list.templateAdded()
    }

    // Called by the section headers' Duplicate button and the Edit menu's Duplicate (#558).
    function duplicateTemplate() {
        list.beforeMutate()
        if (list.editor.duplicate() !== "")
            list.templateAdded()
    }

    function renameBox(regionId: string) {
        boxesList.startRename(regionId)
    }

    function addBox(source: string) {
        if (list.editor.addRegion(source) !== "") {
            list.boxAdded()
            list.boxUsed()
        }
    }

    // A row in the template lists, styled like the sidebar's.
    component TemplateRow: ItemDelegate {
        id: row
        property string iconName
        property bool selected: false

        implicitHeight: 31
        padding: 0
        hoverEnabled: true
        highlighted: selected
        opacity: enabled ? 1.0 : Theme.disabledOpacity
        // Doesn't take focus, so the keys keep reaching the operator controls (#24).
        focusPolicy: Qt.NoFocus

        contentItem: RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.md
            anchors.rightMargin: Theme.md
            spacing: Theme.sm

            VIcon {
                name: row.iconName
                size: 14
                color: row.selected ? Theme.accent : Theme.textTertiary
                Layout.alignment: Qt.AlignVCenter
            }
            Text {
                Layout.fillWidth: true
                text: row.text
                font: row.selected ? Theme.fontBodyMedium : Theme.fontBody
                color: !row.enabled ? Theme.textTertiary
                     : (row.selected || row.hovered ? Theme.textPrimary : Theme.textSecondary)
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
        }

        background: VListRowBackground {
            selected: row.selected
            down: row.down
            hovered: row.hovered
        }
    }

    // One kind's templates under a header with New, Duplicate and Delete buttons, which work while the
    // section is closed. Stage objects are named "stageTemplate…" and "…StageTemplateButton". Title,
    // scripture and lower-third objects follow the same pattern. Lyrics objects are named "template…"
    // and "…TemplateButton".
    component TemplateSection: ColumnLayout {
        id: section
        required property string kind
        required property string title
        required property string iconName
        // The new template's name, which is also the New button's text.
        required property string newName
        required property string newItemText   // in the menus
        required property var entries
        // The text the delete confirmation shows about the items that use the template.
        required property string deleteNote
        readonly property bool open: list.editor.openKinds.includes(kind)
        readonly property bool current: list.editor.kind === kind
        readonly property string infix: kind === "lyrics" ? "" : kind.split("_").map(w => w.charAt(0).toUpperCase() + w.slice(1)).join("")
        readonly property string prefix: infix === "" ? "template" : infix.charAt(0).toLowerCase() + infix.slice(1) + "Template"

        function selectedRow(): Item {
            return rows.itemAt(entries.findIndex(e => e.id === list.editor.templateId))
        }

        Layout.fillWidth: true
        spacing: 0

        CollapsibleHeader {
            objectName: section.prefix + "Header"
            title: section.title
            iconName: section.iconName
            expanded: section.open
            onToggled: list.editor.setKindOpen(section.kind, !section.open)
            actions: [
                HeaderButton {
                    objectName: "new" + section.infix + "TemplateButton"
                    iconName: "plus"
                    tooltipText: section.newName
                    onClicked: list.createTemplate(section.newName, section.kind)
                },
                HeaderButton {
                    objectName: "duplicate" + section.infix + "TemplateButton"
                    iconName: "copy"
                    tooltipText: "Duplicate"
                    enabled: section.current
                    onClicked: list.duplicateTemplate()
                },
                HeaderButton {
                    objectName: "delete" + section.infix + "TemplateButton"
                    iconName: "trash"
                    tooltipText: "Delete…"
                    danger: true
                    enabled: section.current && !list.editor.builtIn
                    onClicked: list.deleteRequested(section.deleteNote)
                }
            ]

            MenuTarget {
                anchors.fill: parent
                key: "templateKind:" + section.kind
                menuFor: () => templateMenu.forSection(section, null)
            }
        }
        ColumnLayout {
            objectName: section.prefix + "List"
            Layout.fillWidth: true
            visible: section.open
            spacing: 0
            Repeater {
                id: rows
                model: section.entries
                delegate: TemplateRow {
                    id: templateRow
                    required property var modelData
                    objectName: section.prefix + "_" + modelData.id
                    Layout.fillWidth: true
                    iconName: section.iconName
                    text: modelData.name + (modelData.builtIn ? " (built in)" : "")
                    selected: modelData.id === list.editor.templateId
                    onClicked: {
                        list.templatePicked(modelData.id)
                        // Delete is for the last thing clicked, so it's for the template, even if a box was picked (#642).
                        DeleteKey.pick(deleteTarget)
                    }

                    DeleteTarget {
                        id: deleteTarget
                        anchors.fill: parent
                        key: "template:" + templateRow.modelData.id
                        enabled: templateRow.selected && !list.editor.builtIn
                        onRequested: list.deleteRequested(section.deleteNote)
                    }
                    MenuTarget {
                        anchors.fill: parent
                        key: deleteTarget.key
                        menuFor: () => templateMenu.forSection(section, templateRow.modelData)
                    }
                }
            }
        }
    }

    component HeaderButton: VIconButton {
        implicitWidth: 24
        implicitHeight: 24
        iconSize: 14
    }

    SplitView {
        anchors.fill: parent
        orientation: Qt.Vertical

        handle: VSplitHandle {
            splitOrientation: Qt.Vertical
        }

        Flickable {
            id: sectionsScroll
            objectName: "templateSections"
            SplitView.fillHeight: true
            SplitView.minimumHeight: 160
            clip: true
            contentWidth: width
            contentHeight: sectionsColumn.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: VScrollBar {}

            MenuTarget {
                parent: sectionsScroll
                anchors.fill: parent
                z: -1
                key: "space:templates"
                menuFor: () => newTemplateMenu
                markRadius: 0
            }

            ColumnLayout {
                id: sectionsColumn
                width: sectionsScroll.width
                spacing: 0
                TemplateSection {
                    id: lyricsSection
                    kind: "lyrics"
                    title: "Lyrics"
                    iconName: "type"
                    newName: "New template"
                    newItemText: "New Template"
                    entries: TemplateLibrary.entries
                    deleteNote: "Songs using it show with the built-in template instead."
                }
                TemplateSection {
                    id: scriptureSection
                    kind: "scripture"
                    title: "Scripture"
                    iconName: "file-text"
                    newName: "New scripture template"
                    newItemText: "New Scripture Template"
                    entries: TemplateLibrary.scriptureEntries
                    deleteNote: "Readings using it show with the built-in Scripture template instead."
                }
                TemplateSection {
                    id: titleSection
                    kind: "title"
                    title: "Titles"
                    iconName: "file-text"
                    newName: "New title template"
                    newItemText: "New Title Template"
                    entries: TemplateLibrary.titleEntries
                    deleteNote: "Text items using it show with the built-in Title template instead."
                }
                TemplateSection {
                    id: lowerThirdSection
                    kind: "lower_third"
                    title: "Lower Thirds"
                    iconName: "layers"
                    newName: "New lower third"
                    newItemText: "New Lower Third"
                    entries: TemplateLibrary.lowerThirdEntries
                    deleteNote: "Items using it fall back to their default template instead."
                }
                TemplateSection {
                    id: stageSection
                    kind: "stage"
                    title: "Stage"
                    iconName: "monitor"
                    newName: "New stage layout"
                    newItemText: "New Stage Layout"
                    entries: TemplateLibrary.stageEntries
                    deleteNote: "A stage display using it shows the built-in Default instead."
                }
            }
        }

        TemplateObjectsList {
            id: boxesList
            SplitView.preferredHeight: 200
            SplitView.minimumHeight: 100
            SplitView.maximumHeight: 360
            regions: list.regions
            selectedId: list.editor.regionId
            editable: !list.editor.builtIn
            canHide: list.editor.kind === "stage"
            maxNameLength: list.editor.maxTextLength
            boxMenuFor: list.boxMenuFor
            spaceMenu: list.spaceMenu
            onPicked: id => list.boxPicked(id)
            // A name being typed is saved to the box it was typed for.
            onRenamed: (id, name) => {
                list.editor.regionId = id
                list.editor.renameRegion(name)
            }
            onMoved: (id, by) => {
                list.beforeMutate()
                list.editor.regionId = id
                list.editor.moveRegion(by)
                list.boxUsed()
            }
            onHiddenToggled: (id, hidden) => {
                list.beforeMutate()
                list.editor.regionId = id
                list.editor.regionHidden = hidden
                list.boxUsed()
            }

            // These buttons add, order and remove boxes (#397). They don't take focus, so each one
            // first commits a name being typed.
            headerActions: [
                // A stage box can show any source. Any other kind's new box shows fixed text.
                HeaderButton {
                    id: addBox
                    objectName: "addBox"
                    iconName: "plus"
                    tooltipText: list.editor.kind === "stage" ? "Add box" : "Add text box"
                    enabled: !list.editor.builtIn
                    onClicked: {
                        list.beforeMutate()
                        if (list.editor.kind === "stage") {
                            addBoxMenu.popup(addBox, 0, addBox.height)
                        } else {
                            list.addBox("fixed_text")
                        }
                    }
                },
                // A box's place in the list is its drawing order, and later boxes draw on top.
                HeaderButton {
                    objectName: "moveBoxUp"
                    iconName: "chevron-up"
                    tooltipText: "Draw under the box before"
                    enabled: list.editor.canMoveUp
                    onClicked: { list.beforeMutate(); list.editor.moveRegion(-1); list.boxUsed() }
                },
                HeaderButton {
                    objectName: "moveBoxDown"
                    iconName: "chevron-down"
                    tooltipText: "Draw over the box after"
                    enabled: list.editor.canMoveDown
                    onClicked: { list.beforeMutate(); list.editor.moveRegion(1); list.boxUsed() }
                },
                HeaderButton {
                    objectName: "removeBox"
                    iconName: "trash"
                    tooltipText: "Delete box"
                    danger: true
                    enabled: list.editor.regionRemovable
                    onClicked: list.boxRemoveRequested()
                }
            ]
        }
    }

    AddBoxMenu {
        id: addBoxMenu
        editor: list.editor
        onChosen: source => list.addBox(source)
    }

    // The right-click menu of a template and of a kind's heading (#571). The template needn't be the open one.
    VMenu {
        id: templateMenu
        objectName: "templateMenu"
        property TemplateSection section: null
        property var entry: null   // the template, as in `section.entries`, or null for the heading

        function forSection(ofSection: TemplateSection, template: var): VMenu {
            section = ofSection
            entry = template
            return templateMenu
        }
        // Opens the template before an item acts on it. While the library is busy, the current template stays open.
        function act(action: var) {
            const id = templateMenu.entry.id
            list.templatePicked(id)
            if (list.editor.templateId === id)
                action()
        }

        VMenuItem {
            objectName: "newTemplateItem"
            text: templateMenu.section?.newItemText ?? ""
            onTriggered: list.createTemplate(templateMenu.section.newName, templateMenu.section.kind)
        }
        VMenuItem {
            objectName: "duplicateTemplateItem"
            text: "Duplicate"
            offered: templateMenu.entry !== null
            onTriggered: templateMenu.act(() => list.duplicateTemplate())
        }
        VMenuItem {
            objectName: "renameTemplateItem"
            text: "Rename…"
            offered: templateMenu.entry?.builtIn === false
            onTriggered: templateMenu.act(() => list.renameRequested())
        }
        VMenuItem {
            objectName: "foldTemplatesItem"
            text: templateMenu.section?.open ? "Collapse" : "Expand"
            offered: templateMenu.entry === null
            onTriggered: list.editor.setKindOpen(templateMenu.section.kind, !templateMenu.section.open)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "deleteTemplateItem"
            text: "Delete…"
            offered: templateMenu.entry?.builtIn === false
            onTriggered: templateMenu.act(() => list.deleteRequested(templateMenu.section.deleteNote))
        }
    }

    // The right-click menu of the space below the templates.
    VMenu {
        id: newTemplateMenu
        objectName: "newTemplateMenu"
        Repeater {
            model: [lyricsSection, scriptureSection, titleSection, lowerThirdSection, stageSection]
            delegate: VMenuItem {
                required property TemplateSection modelData
                objectName: "newTemplateItem_" + modelData.kind
                text: modelData.newItemText
                onTriggered: list.createTemplate(modelData.newName, modelData.kind)
            }
        }
    }

    // Right hairline border
    Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: 1
        color: Theme.borderSubtle
    }
}
