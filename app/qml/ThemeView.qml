pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Theme mode: edit templates (#94, plan 5.4). The list, then a preview at the audience's shape
// over the live background, then the selected region's look and place. Drag the frame or its
// handles on the preview to place the region. Every change saves on its own. A stage template
// (#161) shows as the stage draws it, with a box per source: click one to select it.
Item {
    id: view
    objectName: "themeView"

    // The audience output's width / height; the operator window sets it.
    property real aspect: 16 / 9

    property bool available: true
    // The Box controls' aspect-ratio lock (#400). It applies to both the canvas and the size fields and isn't saved.
    property bool aspectLocked: false
    // Used by Edit > Undo and Redo (#404).
    readonly property TemplateEditor templateEditor: editor

    // Out of every field first, so a number or name still being typed is applied (a close
    // or a click on a list row or icon button doesn't take focus, and the next key would
    // edit the next template). Then the name, then the edits. Never waits: a busy library
    // keeps them pending and retries (TemplateEditor::commit); at quit the editor waits and
    // logs what it can't save.
    function commitPending() {
        view.forceActiveFocus()
        if (nameField.text !== editor.name)
            editor.rename(nameField.text)
        editor.flush()
    }

    // A busy library keeps this template selected with its edits (TemplateEditor::select).
    function pick(templateId: string) {
        commitPending()
        if (templateId !== editor.templateId)
            boxKeysTarget = ""
        editor.templateId = templateId
    }

    // The box the user last picked, as "templateId|regionId". The Delete key acts only on that
    // box (#553), not on one the editor selected: the first box a template opens with, the next
    // box after a removal, or another box an undo selects. pick() and removeBox() clear it, since
    // the box a template opens with, or a box added later, can have the picked box's id.
    property string boxKeysTarget: ""

    // Picking a box on the canvas or in a box list goes through here.
    function focusBoxes(regionId: string) {
        commitPending()
        editor.regionId = regionId
        boxKeysTarget = editor.templateId + "|" + editor.regionId
    }

    TemplateEditor { id: editor }

    // A drag takes focus (commitPending), so Escape reaches here.
    Keys.onEscapePressed: event => {
        if (regionFrame.dragging)
            regionFrame.cancelDrag()
        else
            event.accepted = false
    }

    // Shared by the trash button and the Delete key.
    function removeBox() {
        if (!editor.regionRemovable)
            return
        commitPending()
        editor.removeRegion()
        boxKeysTarget = ""
    }

    // Delete or Backspace removes the selected box (#553) if the user picked it (focusBoxes).
    // Picking a template, New and Duplicate also give the view focus (commitPending), but not the
    // key. When a focused control, such as a combo box, doesn't accept the key, Qt passes the key
    // to the view. The key acts only while the view itself has focus. The handler also ignores a
    // held key's repeats.
    Keys.onPressed: event => {
        const removeKey = event.key === Qt.Key_Delete || event.key === Qt.Key_Backspace
        const hasMod = (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) !== 0
        if (!removeKey || hasMod || view.Window.activeFocusItem !== view || regionFrame.dragging
                || view.boxKeysTarget !== editor.templateId + "|" + editor.regionId)
            return
        if (!event.isAutoRepeat)
            view.removeBox()
        event.accepted = true
    }

    // A row in the template lists, styled like the sidebar's.
    component TemplateRow: ItemDelegate {
        id: row
        property string iconName
        property bool selected: false

        height: 31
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

    // One kind's templates: a header with New / Duplicate / Delete, clear of the sample text
    // however narrow the column is (#165), then the list. Stage objects are named
    // "stageTemplate…" and "…StageTemplateButton", and title, scripture and lower-third ones
    // follow the same pattern. Lyrics ones are "template…" and "…TemplateButton".
    component TemplateSection: ColumnLayout {
        id: templateSection
        required property string kind
        required property string title
        required property string iconName
        required property string newName
        required property var entries
        // The text the delete confirmation shows about the items that use the template.
        required property string deleteNote
        readonly property bool isLyrics: kind === "lyrics"
        readonly property bool current: editor.kind === kind
        readonly property string infix: isLyrics ? "" : kind.split("_").map(w => w.charAt(0).toUpperCase() + w.slice(1)).join("")
        readonly property string prefix: isLyrics ? "template" : infix.charAt(0).toLowerCase() + infix.slice(1) + "Template"

        Layout.fillWidth: true
        spacing: Theme.sm

        VSectionHeader {
            Layout.fillWidth: true
            title: templateSection.title
            iconName: templateSection.iconName

            RowLayout {
                objectName: templateSection.prefix + "Actions"
                spacing: Theme.xs
                VIconButton {
                    objectName: "new" + templateSection.infix + "TemplateButton"
                    iconName: "plus"
                    tooltipText: templateSection.newName
                    onClicked: {
                        view.commitPending()
                        editor.create(templateSection.newName, templateSection.kind)
                    }
                }
                VIconButton {
                    objectName: "duplicate" + templateSection.infix + "TemplateButton"
                    iconName: "copy"
                    tooltipText: "Duplicate"
                    enabled: templateSection.current
                    onClicked: {
                        view.commitPending()
                        editor.duplicate()
                    }
                }
                VIconButton {
                    objectName: "delete" + templateSection.infix + "TemplateButton"
                    iconName: "trash"
                    tooltipText: "Delete…"
                    danger: true
                    enabled: templateSection.current && !editor.builtIn
                    onClicked: confirmDelete.ask(templateSection.deleteNote)
                }
            }
        }
        ListView {
            objectName: templateSection.prefix + "List"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 160)
            clip: true
            interactive: contentHeight > height
            model: templateSection.entries
            delegate: TemplateRow {
                required property var modelData
                objectName: templateSection.prefix + "_" + modelData.id
                width: ListView.view.width
                iconName: templateSection.iconName
                text: modelData.name + (modelData.builtIn ? " (built in)" : "")
                selected: modelData.id === editor.templateId
                onClicked: view.pick(modelData.id)
            }
        }
    }

    readonly property var style: editor.style
    readonly property bool stageKind: editor.kind === "stage"
    readonly property bool lowerThirdKind: editor.kind === "lower_third"
    // The values the style controls show. During a drag, they show the frame being dragged, as the
    // canvas does.
    readonly property var shownStyle: {
        if (!regionFrame.dragging)
            return view.style
        const f = regionFrame.dragFrame
        return Object.assign({}, view.style, {frame: {x: f.x, y: f.y, w: f.width, h: f.height}})
    }
    // The canvas's width divided by its height. It matches the audience output, or the stage output,
    // which is always 16:9.
    readonly property real shape: stageKind ? 16 / 9 : aspect
    // The pixel size the controls work in. It is the template at 1080 lines tall, in the canvas's
    // aspect ratio.
    readonly property int refHeight: 1080
    readonly property int refWidth: Math.round(refHeight * shape)

    // Turns "shadow.opacity" into {"shadow": {"opacity": v}}, the shape TemplateEditor.setStyle takes.
    function nested(path: string, value: var): var {
        const keys = path.split(".")
        let o = value
        for (let i = keys.length - 1; i >= 0; --i)
            o = {[keys[i]]: o}
        return o
    }
    // Read once per change: each read of editor.regions builds the list anew.
    readonly property var regions: editor.regions

    DeleteConfirm {
        id: confirmDelete
        objectName: "confirmDeleteTemplate"
        title: "Delete \"" + editor.name + "\"?"
        // Set as it opens: a binding re-lays the closed dialog out on every template picked.
        function ask(note: string) {
            confirmDelete.message = note
            open()
        }
        onAccepted: editor.remove()
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: Theme.md
        spacing: Theme.md

        // The templates. New / Duplicate / Delete sit in the header, clear of the sample text
        // however narrow the column is (#165).
        ColumnLayout {
            id: listColumn
            Layout.preferredWidth: 200
            Layout.minimumWidth: 200
            Layout.maximumWidth: 200
            Layout.fillHeight: true
            spacing: Theme.sm
            Flickable {
                id: templateSectionsScroll
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                contentWidth: width
                contentHeight: templateSectionsColumn.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: VScrollBar {}

                ColumnLayout {
                    id: templateSectionsColumn
                    width: templateSectionsScroll.width
                    spacing: Theme.sm
                    TemplateSection {
                        kind: "lyrics"
                        title: "Lyrics"
                        iconName: "type"
                        newName: "New template"
                        entries: TemplateLibrary.entries
                        deleteNote: "Songs using it show with the built-in template instead."
                    }
                    TemplateSection {
                        kind: "scripture"
                        title: "Scripture"
                        iconName: "file-text"
                        newName: "New scripture template"
                        entries: TemplateLibrary.scriptureEntries
                        deleteNote: "Readings using it show with the built-in Scripture template instead."
                    }
                    TemplateSection {
                        kind: "title"
                        title: "Titles"
                        iconName: "file-text"
                        newName: "New title template"
                        entries: TemplateLibrary.titleEntries
                        deleteNote: "Text items using it show with the built-in Title template instead."
                    }
                    TemplateSection {
                        kind: "lower_third"
                        title: "Lower Thirds"
                        iconName: "layers"
                        newName: "New lower third"
                        entries: TemplateLibrary.lowerThirdEntries
                        deleteNote: "Items using it fall back to their default template instead."
                    }
                    TemplateSection {
                        kind: "stage"
                        title: "Stage"
                        iconName: "monitor"
                        newName: "New stage layout"
                        entries: TemplateLibrary.stageEntries
                        deleteNote: "A stage display using it shows the built-in Default instead."
                    }
                }
            }
            TextField {
                id: nameField
                objectName: "templateName"
                Layout.fillWidth: true
                enabled: !editor.builtIn
                placeholderText: "Name"
                maximumLength: editor.maxTextLength
                text: editor.name
                onEditingFinished: editor.rename(text)
            }
            // A stage template's boxes (#522). A name being typed is saved to the box it was typed for.
            StageObjectsList {
                visible: view.stageKind
                Layout.fillWidth: true
                Layout.preferredHeight: 220
                Layout.minimumHeight: 120
                regions: view.regions
                selectedId: editor.regionId
                editable: !editor.builtIn
                maxNameLength: editor.maxTextLength
                onPicked: id => {
                    view.focusBoxes(id)
                }
                onRenamed: (id, name) => {
                    editor.regionId = id
                    editor.renameRegion(name)
                }
                onMoved: (id, by) => {
                    view.commitPending()
                    editor.regionId = id
                    editor.moveRegion(by)
                }
                onHiddenToggled: (id, hidden) => {
                    view.commitPending()
                    editor.regionId = id
                    editor.regionHidden = hidden
                }
            }
        }

        // The preview with its sample text, and the region's properties: beside it when
        // there's room, below it otherwise (the center at 1280 px, with both side panes, is
        // about 700 px wide).
        GridLayout {
            id: editorArea
            readonly property int propertiesWidth: 400
            readonly property int minPreviewWidth: 460
            // The space the row leaves the grid, not the grid's own width, which its columns change.
            readonly property real space: view.width - listColumn.Layout.preferredWidth - 3 * Theme.md
            readonly property bool wide: space >= propertiesWidth + columnSpacing + minPreviewWidth
            Layout.fillWidth: true
            Layout.fillHeight: true
            columns: wide ? 2 : 1
            columnSpacing: Theme.md
            rowSpacing: Theme.md

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: Theme.sm

                Label {
                    objectName: "templateProblems"
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: [editor.error].concat(editor.warnings).filter(s => s !== "").join("\n")
                    wrapMode: Text.WordWrap
                    color: Theme.warning
                }
                Label {
                    Layout.fillWidth: true
                    visible: editor.builtIn
                    text: "The built-in template can't be changed. Duplicate it to make one you can."
                    wrapMode: Text.WordWrap
                    color: Theme.textSecondary
                }

                // The pasteboard is the margin around the screen. It gives handles and captions at the
                // screen's edges room to show (#522).
                Rectangle {
                    id: stageArea
                    objectName: "templatePasteboard"
                    readonly property real pad: 24
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: Theme.bgPanel
                    radius: Theme.radiusSm

                    Rectangle {
                        id: stage
                        objectName: "templatePreview"
                        // A stage template is drawn on the 16:9 canvas the stage output scales.
                        readonly property real fit: Math.max(0, Math.min(stageArea.width - 2 * stageArea.pad,
                                                                         (stageArea.height - 2 * stageArea.pad) * view.shape))
                        width: fit
                        height: fit / view.shape
                        anchors.centerIn: parent
                        color: Theme.canvasBlack
                        // Only the output preview clips to the screen. The frame, its handles, and the
                        // box captions can extend onto the pasteboard.

                        // Outlines the screen's edge.
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: -1
                            color: "transparent"
                            border.color: Theme.borderStrong
                            border.width: 1
                        }

                        // A lyrics template shows the sample text over the template's background, else
                        // over the audience's current background, if any. It loads only while visible, so
                        // dragging a stage box doesn't render the lyrics preview on every move.
                        Loader {
                            anchors.fill: parent
                            active: !view.stageKind
                            clip: true
                            sourceComponent: SlideImage {
                                content: editor.preview
                                backdrop: false   // the canvas is the screen
                                liveBackground: editor.backgroundId === ""
                                backgroundColor: editor.backgroundId.startsWith("#") ? editor.backgroundId : ""
                                backgroundStill: MediaLibrary.revision >= 0 && editor.backgroundId !== "" && backgroundColor === ""
                                                 ? MediaLibrary.asset(editor.backgroundId).thumbnail ?? "" : ""
                                // It draws only the main region.
                                frameOverride: regionFrame.dragging && editor.regionId === "main"
                                               ? regionFrame.dragFrame : Qt.rect(0, 0, 0, 0)
                            }
                        }

                        // A stage template as the stage draws it, with sample text, and a box
                        // per region under the selected one's frame. The canvas doesn't draw a hidden
                        // box, but it shows the box's outline and caption.
                        Loader {
                            anchors.fill: parent
                            active: view.stageKind
                            sourceComponent: Item {
                                StageRegions {
                                    id: stagePreview
                                    objectName: "stageTemplatePreview"
                                    anchors.fill: parent
                                    clip: true
                                    regions: view.regions.filter(r => !r.hidden)
                                    backgroundColor: editor.backgroundColor
                                    texts: ({
                                        current_slide: editor.sampleText,
                                        next_slide: "Through many dangers, toils and snares",
                                        item_title: stagePreview.titleLine("Amazing Grace", 1, 6),
                                        group_name: "Verse 1",
                                        notes: "Build into the chorus",
                                        next_slide_notes: "Hold, then all in",
                                        next_slide_group: "Verse 1",
                                        next_arrangement_group: "Chorus",
                                        // A picture box shows the name of what it draws here.
                                        current_slide_image: "Current slide image",
                                        next_slide_image: "Next slide image",
                                        audience_output: "Audience output"
                                    })
                                    hasSlide: true
                                    frameOverrideRegionId: editor.regionId
                                    frameOverride: regionFrame.dragging ? regionFrame.dragFrame : Qt.rect(0, 0, 0, 0)
                                }

                                // Pressing a box selects it and drags it. Smaller boxes stack higher,
                                // so the smallest box under a press gets it and one inside another
                                // can still be picked. By count, not by `regions`, which is a new
                                // list after every edit: the delegates, and the press being
                                // dragged, stay.
                                Repeater {
                                    model: view.regions.length
                                    delegate: Item {
                                        id: box
                                        required property int index
                                        readonly property var region: view.regions[index] ?? {id: "", name: "", caption: "", hidden: false,
                                                                                              style: {frame: Qt.rect(0, 0, 0, 0)}}
                                        objectName: "stageBox_" + region.id
                                        readonly property rect frame: regionFrame.dragging && region.id === editor.regionId
                                                                      ? regionFrame.dragFrame : region.style.frame
                                        // Every box stacks above the stage preview (z 0), which paints the whole
                                        // screen. Shown boxes stack above every hidden box, so a shown box gets
                                        // the press where they overlap. A hidden box gets a press only where no
                                        // shown box covers it.
                                        z: (hidden ? 1 : 2) - frame.width * frame.height
                                        x: stage.width * frame.x
                                        y: stage.height * frame.y
                                        width: stage.width * frame.width
                                        height: stage.height * frame.height

                                        readonly property bool hidden: region.hidden
                                        readonly property bool selected: region.id === editor.regionId

                                        Rectangle {
                                            anchors.fill: parent
                                            color: "transparent"
                                            border.color: Theme.borderStrong
                                            border.width: 1
                                            opacity: box.hidden ? 0.5 : 1
                                        }
                                        // The box's caption sits above the box, as in ProPresenter, on the
                                        // editor's canvas only (#522). It can overlap the box above or
                                        // extend onto the pasteboard.
                                        Text {
                                            objectName: "stageCaption_" + box.region.id
                                            x: 0
                                            y: -height - 1
                                            // At least 80 px for a narrow box, but not past the pasteboard's right edge.
                                            width: Math.max(box.width, Math.min(80, stage.width + stageArea.pad - box.x))
                                            text: box.region.caption
                                            color: box.selected ? Theme.accent : Theme.textSecondary
                                            opacity: box.hidden ? 0.6 : 1
                                            font: Theme.fontCaption
                                            elide: Text.ElideRight
                                            style: Text.Outline
                                            styleColor: Theme.canvasBlack
                                        }
                                        MouseArea {
                                            id: boxArea
                                            anchors.fill: parent
                                            cursorShape: editor.builtIn ? Qt.ArrowCursor : Qt.SizeAllCursor
                                            onPressed: mouse => {
                                                // A MouseArea takes no focus: out of a field first, so a
                                                // value being typed lands on the box it was typed for,
                                                // before this box is selected (the drag's own
                                                // focusBoxes comes after).
                                                view.focusBoxes(box.region.id)
                                                regionFrame.beginDrag(boxArea, mouse.x, mouse.y)
                                            }
                                            onPositionChanged: mouse => regionFrame.updateDrag(boxArea, mouse.x, mouse.y,
                                                                                               regionFrame.allEdges, mouse.modifiers)
                                            onReleased: regionFrame.endDrag()
                                            onCanceled: regionFrame.cancelDrag()
                                        }
                                    }
                                }
                            }
                        }

                        // The safe area that the Box align buttons align to. It is a guide on the
                        // canvas and isn't drawn on the outputs. It comes after both previews so it
                        // draws on top of them, since they fill the whole screen.
                        Rectangle {
                            objectName: "safeAreaGuide"
                            x: stage.width * editor.safeAreaX
                            y: stage.height * editor.safeAreaY
                            width: stage.width * (1 - 2 * editor.safeAreaX)
                            height: stage.height * (1 - 2 * editor.safeAreaY)
                            color: "transparent"
                            border.color: Theme.accentMuted
                            border.width: 1
                        }

                        // The region's frame: drag inside to move it, a handle to resize it. Its
                        // handles sit above a stage template's boxes; moving one is the boxes' own
                        // job, so a smaller box inside the selected one can still be pressed. The
                        // template changes once, on release.
                        RegionFrameOverlay {
                            id: regionFrame
                            objectName: "regionFrame"
                            artboard: stage
                            frame: {
                                const f = view.style.frame
                                return f ? Qt.rect(f.x, f.y, f.w, f.h) : Qt.rect(0, 0, 1, 1)
                            }
                            preview: editor.previewDragFrame
                            commit: editor.dragFrame
                            aspectLocked: view.aspectLocked
                            dragKey: editor.templateId + "|" + editor.regionId
                            minimumSize: 0   // on a stage box's outline, whatever its size
                            enabled: !editor.builtIn
                            moveEnabled: !view.stageKind
                            onDragStarting: view.focusBoxes(editor.regionId)
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm
                    Label {
                        objectName: "sampleLabel"
                        Layout.alignment: Qt.AlignTop
                        topPadding: sampleText.topPadding + 1   // the frame's border
                        text: "Sample text"
                        color: Theme.textPrimary
                    }
                    // The frame is the layout item, not the text: its implicit width is zero, so
                    // fillWidth alone sizes it and typing never moves it or pushes it into the
                    // template list (#152).
                    Rectangle {
                        objectName: "sampleTextFrame"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 70
                        radius: Theme.radiusSm
                        color: Theme.bgSurface
                        border.width: sampleText.activeFocus ? 1.5 : 1
                        border.color: sampleText.activeFocus
                                      ? Theme.accent
                                      : (sampleText.hovered ? Theme.borderStrong : Theme.borderDefault)

                        Behavior on border.color {
                            ColorAnimation {
                                duration: Theme.durationFast
                                easing.type: Theme.easingType
                            }
                        }

                        ScrollView {
                            objectName: "sampleTextScroll"
                            anchors.fill: parent
                            anchors.margins: 1
                            clip: true
                            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                            ScrollBar.vertical: VScrollBar {}

                            TextArea {
                                id: sampleText
                                objectName: "sampleText"
                                font: Theme.fontBody
                                color: Theme.textPrimary
                                selectionColor: Theme.accentMuted
                                selectedTextColor: Theme.textPrimary
                                selectByMouse: true
                                padding: Theme.md - 2
                                wrapMode: TextArea.Wrap
                                background: Item {}
                                text: editor.sampleText
                                onTextChanged: editor.sampleText = text
                            }
                        }
                    }
                    VButton {
                        objectName: "longLinesButton"
                        compact: true
                        Layout.alignment: Qt.AlignTop
                        text: "Long lines"
                        onClicked: editor.sampleText = "Through many dangers, toils and snares, I have already come\n"
                                                       + "'Tis grace hath brought me safe thus far, and grace will lead me home\n"
                                                       + "The Lord has promised good to me, His word my hope secures\n"
                                                       + "He will my shield and portion be, as long as life endures"
                    }
                }
            }

            // The selected region's properties.
            ScrollView {
                id: regionProperties
                objectName: "regionProperties"
                Layout.fillWidth: !editorArea.wide
                Layout.preferredWidth: editorArea.wide ? editorArea.propertiesWidth : -1
                Layout.fillHeight: editorArea.wide
                Layout.preferredHeight: editorArea.wide ? -1 : Math.round(view.height * 0.4)
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width
                    spacing: Theme.sm

                    // A stage template's background (#395).
                    RowLayout {
                        visible: view.stageKind
                        enabled: !editor.builtIn
                        Layout.fillWidth: true
                        spacing: Theme.sm
                        Label { text: "Background"; color: Theme.textPrimary; Layout.fillWidth: true }
                        VColorSwatch {
                            objectName: "stageBackgroundSwatch"
                            color: editor.backgroundColor
                            tooltipText: "Stage background color"
                            onClicked: {
                                stageBackgroundDialog.selectedColor = color
                                stageBackgroundDialog.open()
                            }
                        }
                        // No alpha, so the stage output can't show through.
                        VColorDialog {
                            id: stageBackgroundDialog
                            objectName: "stageBackgroundDialog"
                            onAccepted: editor.setBackgroundColor(selectedColor.toString())
                        }
                    }

                    // Controls for the template's boxes. They add, order, remove and name boxes (#397)
                    // and set a fixed-text box's text (#395). The buttons don't take focus, so each
                    // button first commits a name being typed.
                    ColumnLayout {
                        enabled: !editor.builtIn
                        Layout.fillWidth: true
                        spacing: Theme.sm
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.sm
                            Label { text: "Box"; color: Theme.textPrimary; font.bold: true; Layout.fillWidth: true }
                            // A stage box can show any source. Any other kind's new box shows fixed text.
                            VButton {
                                id: addBox
                                objectName: "addBox"
                                compact: true
                                iconName: "plus"
                                text: view.stageKind ? "Add box" : "Add text box"
                                onClicked: {
                                    view.commitPending()
                                    if (view.stageKind)
                                        addBoxMenu.popup(addBox, 0, addBox.height)
                                    else
                                        editor.addRegion("fixed_text")
                                }
                            }
                            // A box's place in the list is its drawing order, and later boxes draw on top.
                            VIconButton {
                                objectName: "moveBoxUp"
                                iconName: "chevron-up"
                                compact: true
                                tooltipText: "Draw under the box before"
                                enabled: editor.canMoveUp
                                onClicked: { view.commitPending(); editor.moveRegion(-1) }
                            }
                            VIconButton {
                                objectName: "moveBoxDown"
                                iconName: "chevron-down"
                                compact: true
                                tooltipText: "Draw over the box after"
                                enabled: editor.canMoveDown
                                onClicked: { view.commitPending(); editor.moveRegion(1) }
                            }
                            VIconButton {
                                objectName: "removeBox"
                                iconName: "trash"
                                tooltipText: "Delete box"
                                danger: true
                                enabled: editor.regionRemovable
                                onClicked: view.removeBox()
                            }
                        }
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.sm
                            Label { text: "Name"; color: Theme.textPrimary }
                            TextField {
                                objectName: "regionName"
                                Layout.fillWidth: true
                                placeholderText: editor.regionId
                                maximumLength: editor.maxTextLength
                                text: editor.regionName
                                onEditingFinished: editor.renameRegion(text)
                            }
                        }
                        // What a fixed-text box shows (#395).
                        RowLayout {
                            Layout.fillWidth: true
                            visible: editor.regionSource === "fixed_text"
                            spacing: Theme.sm
                            Label { text: "Text"; color: Theme.textPrimary }
                            TextField {
                                objectName: "fixedText"
                                Layout.fillWidth: true
                                placeholderText: view.stageKind ? "Shown on the stage" : "Shown on every slide"
                                maximumLength: editor.maxTextLength
                                text: editor.fixedText
                                onTextEdited: editor.setFixedText(text)
                            }
                        }
                    }

                    // What a stage box shows: its source, and a clock box's format (#394).
                    ColumnLayout {
                        visible: view.stageKind
                        enabled: !editor.builtIn
                        Layout.fillWidth: true
                        spacing: Theme.sm
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.sm
                            Label { text: "Shows"; color: Theme.textPrimary }
                            VComboBox {
                                objectName: "regionSource"
                                Layout.fillWidth: true
                                model: editor.sources
                                textRole: "name"
                                valueRole: "source"
                                // A source from a later version matches nothing and shows as such.
                                currentIndex: indexOfValue(editor.regionSource)
                                displayText: currentIndex < 0 ? "Unknown (from a later version)" : currentText
                                onActivated: editor.regionSource = currentValue
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: editor.regionSource === "message"
                            text: "The stage doesn't show messages yet."
                            wrapMode: Text.WordWrap
                            color: Theme.textSecondary
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: editor.regionSource === "clock"
                            spacing: Theme.sm
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.sm
                                Label { text: "Clock"; color: Theme.textPrimary }
                                VComboBox {
                                    objectName: "clockHoursChoice"
                                    Layout.fillWidth: true
                                    model: [{text: "12-hour", twelveHour: true}, {text: "24-hour", twelveHour: false}]
                                    textRole: "text"
                                    valueRole: "twelveHour"
                                    currentIndex: indexOfValue(editor.clockFormat.twelveHour)
                                    onActivated: editor.setClockFormat({twelveHour: currentValue})
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.md
                                // A 24-hour clock shows no AM/PM, so the AM/PM checkbox shows unchecked.
                                VCheckBox {
                                    objectName: "clockAmPm"
                                    text: "AM/PM"
                                    enabled: editor.clockFormat.twelveHour
                                    checked: editor.clockFormat.twelveHour && editor.clockFormat.amPm
                                    onClicked: editor.setClockFormat({amPm: checked})
                                }
                                VCheckBox {
                                    objectName: "clockSeconds"
                                    text: "Seconds"
                                    checked: editor.clockFormat.seconds
                                    onClicked: editor.setClockFormat({seconds: checked})
                                }
                                Item { Layout.fillWidth: true }
                            }
                        }
                    }
                    VMenu {
                        id: addBoxMenu
                        minimumWidth: 180
                        Repeater {
                            model: editor.sources
                            delegate: VMenuItem {
                                required property var modelData
                                objectName: "addStageBox_" + modelData.source
                                text: modelData.name
                                onTriggered: editor.addRegion(modelData.source)
                            }
                        }
                    }

                    // Edit mode's text and box controls (#390). A template has no layer beneath it,
                    // so no control shows a value as overridden or mixed.
                    TextStylePanel {
                        id: textPanel
                        Layout.fillWidth: true
                        // Mid-drag, the fields show the frame being dragged, as the canvas does.
                        style: view.shownStyle
                        regions: view.regions
                        regionId: editor.regionId
                        hasCopiedStyle: editor.hasCopiedStyle
                        // The Objects list selects a stage template's boxes.
                        regionPickerVisible: !view.stageKind
                        colorNote: editor.regionOnPill
                                   ? "Group labels take their text color from the group's color, and have no outline."
                                   : ""
                        // A built-in's look can still be copied.
                        editable: !editor.builtIn
                        refHeight: view.refHeight
                        // A name being typed goes to the box it was typed for.
                        onRegionChosen: id => {
                            view.focusBoxes(id)
                        }
                        onEdited: (path, value) => editor.setStyle(view.nested(path, value))
                        onTextSizeEdited: (size, fixed) => editor.setTextSize(size, fixed)
                        onFixedScalingToggled: fixed => editor.setFixedScaling(fixed)
                        onCopyStyleRequested: editor.copyStyle()
                        onPasteStyleRequested: editor.pasteStyle()
                        onOutlineToggled: textPanel.outlineExpanded = !textPanel.outlineExpanded
                        onShadowToggled: textPanel.shadowExpanded = !textPanel.shadowExpanded
                    }
                    BoxStylePanel {
                        id: boxPanel
                        Layout.fillWidth: true
                        enabled: !editor.builtIn
                        Layout.topMargin: Theme.sm
                        style: view.shownStyle
                        refWidth: view.refWidth
                        refHeight: view.refHeight
                        resettable: false
                        onAlignRequested: edge => editor.alignFrame(edge)
                        onEdited: (path, value) => editor.setStyle(view.nested(path, value))
                        onFillToggled: boxPanel.fillExpanded = !boxPanel.fillExpanded
                        onStrokeToggled: boxPanel.strokeExpanded = !boxPanel.strokeExpanded
                        onShadowToggled: boxPanel.shadowExpanded = !boxPanel.shadowExpanded
                        aspectLocked: view.aspectLocked
                        onAspectLockToggled: view.aspectLocked = !view.aspectLocked
                        onResizeRequested: (orientation, size) => editor.resizeFrame(orientation, size, view.aspectLocked)
                    }

                    // The safe area is the guide on the canvas that the Box align buttons align to.
                    // A stage template has one too (#522).
                    ColumnLayout {
                        enabled: !editor.builtIn
                        Layout.fillWidth: true
                        spacing: Theme.sm
                        Label { text: "Safe area (each side)"; color: Theme.textPrimary; font.bold: true; Layout.topMargin: Theme.sm }
                        // Two to a row when the panel is narrow.
                        GridLayout {
                            columns: regionProperties.availableWidth >= 440 ? 4 : 2
                            columnSpacing: 6
                            Label { text: "Sides"; color: Theme.textPrimary }
                            PercentField { objectName: "safeAreaX"; to: editor.maxSafeArea * 100; fraction: editor.safeAreaX; onFractionEdited: f => editor.setSafeArea(f, editor.safeAreaY) }
                            Label { text: "Top, bottom"; color: Theme.textPrimary }
                            PercentField { objectName: "safeAreaY"; to: editor.maxSafeArea * 100; fraction: editor.safeAreaY; onFractionEdited: f => editor.setSafeArea(editor.safeAreaX, f) }
                        }
                    }

                    // Draws the background and transitions for any template except a stage template. A stage
                    // template draws its boxes on its own color, set above, without transitions.
                    ColumnLayout {
                        visible: !view.stageKind
                        enabled: !editor.builtIn
                        Layout.fillWidth: true
                        spacing: Theme.sm

                        // #535: lower thirds are overlays on the live background, so they carry no background.
                        RowLayout {
                            visible: !view.lowerThirdKind
                            Layout.fillWidth: true
                            Layout.topMargin: Theme.sm
                            spacing: Theme.sm
                            Label { text: "Background"; color: Theme.textPrimary; font.bold: true; Layout.fillWidth: true }
                            VButton {
                                objectName: "templateBackground"
                                text: editor.backgroundId !== "" ? "Background set ✓" : "Choose background…"
                                iconName: "image"
                                compact: true
                                onClicked: templateBackgroundPicker.pick(editor.backgroundId, id => editor.setBackgroundId(id))
                            }
                            BackgroundPicker {
                                id: templateBackgroundPicker
                                objectName: "templateBackgroundPicker"
                            }
                        }
                        Label {
                            visible: !view.lowerThirdKind
                            Layout.fillWidth: true
                            text: "Slides show it when the service item, the slide, the section, and the song have no background."
                            wrapMode: Text.WordWrap
                            color: Theme.textSecondary
                        }

                        Label { text: "Transitions"; color: Theme.textPrimary; font.bold: true; Layout.topMargin: Theme.sm }
                        TransitionControls {
                            objectName: "contentTransition"
                            label: view.lowerThirdKind ? "Lower third" : "Text"
                            maxMs: editor.maxTransitionMs
                            transition: editor.transitions.content
                            onEdited: change => editor.setTransition("content", change)
                        }
                        TransitionControls {
                            visible: !view.lowerThirdKind
                            objectName: "backgroundTransition"
                            label: "Background"
                            maxMs: editor.maxTransitionMs
                            transition: editor.transitions.background
                            onEdited: change => editor.setTransition("background", change)
                        }
                        Label {
                            visible: !view.lowerThirdKind
                            Layout.fillWidth: true
                            text: "Saved with the template. The background transition is used when the background is picked, cleared, or shown again."
                            wrapMode: Text.WordWrap
                            color: Theme.textSecondary
                        }

                        // Only a lyrics template has a credit line (#362).
                        ColumnLayout {
                            objectName: "creditLine"
                            visible: editor.kind === "lyrics"
                            Layout.fillWidth: true
                            spacing: Theme.sm
                            Label { text: "Credit line"; color: Theme.textPrimary; font.bold: true; Layout.topMargin: Theme.sm }
                            VComboBox {
                                objectName: "creditSlides"
                                Layout.fillWidth: true
                                model: [{ text: "Off", value: "none" }, { text: "First slide", value: "first" },
                                        { text: "Last slide", value: "last" }, { text: "First and last slides", value: "first_and_last" }]
                                textRole: "text"
                                valueRole: "value"
                                currentIndex: indexOfValue(editor.creditSlides)
                                onActivated: editor.creditSlides = currentValue
                            }
                            Label {
                                Layout.fillWidth: true
                                text: "Shows a song's authors, copyright, and CCLI song number, with the CCLI license number from Settings. Style and place it as the Credit region."
                                wrapMode: Text.WordWrap
                                color: Theme.textSecondary
                            }
                        }

                        // Only a lower-third template chooses which outputs show it (#387).
                        ColumnLayout {
                            objectName: "lowerThirdRouting"
                            visible: view.lowerThirdKind
                            Layout.fillWidth: true
                            spacing: Theme.sm
                            Label { text: "Show on"; color: Theme.textPrimary; font.bold: true; Layout.topMargin: Theme.sm }
                            VComboBox {
                                objectName: "lowerThirdRoute"
                                Layout.fillWidth: true
                                model: [{ text: "Both (Main & Livestream)", value: "both" },
                                        { text: "Main screen only", value: "main" },
                                        { text: "Livestream only", value: "livestream" }]
                                textRole: "text"
                                valueRole: "value"
                                currentIndex: indexOfValue(editor.lowerThirdRoute)
                                onActivated: editor.lowerThirdRoute = currentValue
                            }
                            Label {
                                Layout.fillWidth: true
                                text: "Sets which outputs draw lower thirds using this template. Individual service items can override this from their menu."
                                wrapMode: Text.WordWrap
                                color: Theme.textSecondary
                            }
                        }
                    }
                }
            }
        }
    }
}
