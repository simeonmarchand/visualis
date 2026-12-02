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
    readonly property bool dialogOpen: confirmDelete.visible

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
        editor.templateId = templateId
    }

    TemplateEditor { id: editor }

    // A row in the template lists, styled like the sidebar's.
    component TemplateRow: ItemDelegate {
        id: row
        property string iconName
        property bool selected: false

        height: 31
        padding: 0
        hoverEnabled: true
        highlighted: selected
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

        background: Rectangle {
            radius: Theme.radiusSm
            color: row.selected ? Theme.accentMuted
                 : (row.down ? Theme.bgSurfacePressed
                 : (row.hovered ? Theme.bgSurfaceHover : "transparent"))
        }
    }

    // One kind's templates: a header with New / Duplicate / Delete, clear of the sample text
    // however narrow the column is (#165), then the list. Stage objects are named
    // "stageTemplate…" and "…StageTemplateButton", lyrics ones "template…" and "…TemplateButton".
    // The lyrics list takes the column's height; the stage list is as tall as its rows.
    component TemplateSection: ColumnLayout {
        id: templateSection
        required property string kind
        required property string title
        required property string iconName
        required property string newName
        required property var entries
        readonly property bool isStage: kind === "stage"
        readonly property bool current: editor.kind === kind
        readonly property string infix: isStage ? "Stage" : ""

        Layout.fillWidth: true
        spacing: Theme.sm

        VSectionHeader {
            Layout.fillWidth: true
            title: templateSection.title
            iconName: templateSection.iconName

            RowLayout {
                objectName: templateSection.isStage ? "stageTemplateActions" : "templateActions"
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
                    onClicked: confirmDelete.ask()
                }
            }
        }
        ListView {
            objectName: templateSection.isStage ? "stageTemplateList" : "templateList"
            Layout.fillWidth: true
            Layout.fillHeight: !templateSection.isStage
            Layout.preferredHeight: templateSection.isStage ? Math.min(contentHeight, 160) : -1
            clip: true
            interactive: !templateSection.isStage || contentHeight > height
            model: templateSection.entries
            delegate: TemplateRow {
                required property var modelData
                objectName: (templateSection.isStage ? "stageTemplate_" : "template_") + modelData.id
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
    // Read once per change: each read of editor.regions builds the list anew.
    readonly property var regions: editor.regions

    Dialog {
        id: confirmDelete
        objectName: "confirmDeleteTemplate"
        title: "Delete \"" + editor.name + "\"?"
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        standardButtons: Dialog.Yes | Dialog.Cancel
        // Set as it opens: a binding re-lays the closed dialog out on every template picked.
        function ask() {
            consequence.text = view.stageKind ? "A stage display using it shows the built-in Default instead."
                                              : "Songs using it show with the built-in template instead."
            open()
        }
        Label { id: consequence }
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
            TemplateSection {
                kind: "lyrics"
                title: "Lyrics"
                iconName: "type"
                newName: "New template"
                entries: TemplateLibrary.entries
                Layout.fillHeight: true
            }
            TemplateSection {
                kind: "stage"
                title: "Stage"
                iconName: "monitor"
                newName: "New stage layout"
                entries: TemplateLibrary.stageEntries
            }
            TextField {
                id: nameField
                objectName: "templateName"
                Layout.fillWidth: true
                enabled: !editor.builtIn
                placeholderText: "Name"
                maximumLength: 200   // templatelimits::kTextLength
                text: editor.name
                onEditingFinished: editor.rename(text)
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
                    color: Theme.cued
                }
                Label {
                    Layout.fillWidth: true
                    visible: editor.builtIn
                    text: "The built-in template can't be changed. Duplicate it to make one you can."
                    wrapMode: Text.WordWrap
                    color: Theme.textSecondary
                }

                Item {
                    id: stageArea
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    Rectangle {
                        id: stage
                        objectName: "templatePreview"
                        // A stage template is drawn on the 16:9 canvas the stage output scales.
                        readonly property real shape: view.stageKind ? 16 / 9 : view.aspect
                        readonly property real fit: Math.min(stageArea.width, stageArea.height * shape)
                        width: fit
                        height: fit / shape
                        anchors.centerIn: parent
                        color: Theme.canvasBlack
                        clip: true

                        // A lyrics template: the sample text over the audience's background now,
                        // if any, and the safe area. Loaded only while it shows, so a stage box
                        // drag doesn't render the lyrics preview on every move.
                        Loader {
                            anchors.fill: parent
                            active: !view.stageKind
                            sourceComponent: Item {
                                BackgroundView { anchors.fill: parent }
                                AudienceLyrics {
                                    anchors.fill: parent
                                    content: editor.preview
                                    showsLive: false
                                }
                                // A guide only, not drawn on the outputs.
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
                            }
                        }

                        // A stage template as the stage draws it, with sample text, and a box
                        // per region under the selected one's frame.
                        Loader {
                            anchors.fill: parent
                            active: view.stageKind
                            sourceComponent: Rectangle {
                                color: "black"   // the stage output's background
                                StageRegions {
                                    id: stagePreview
                                    objectName: "stageTemplatePreview"
                                    anchors.fill: parent
                                    regions: view.regions
                                    texts: ({
                                        current_slide: editor.sampleText,
                                        next_slide: "Through many dangers, toils and snares",
                                        item_title: stagePreview.titleLine("Amazing Grace", 1, 6),
                                        group_name: "Verse 1",
                                        notes: "Build into the chorus"
                                    })
                                    hasSlide: true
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
                                        readonly property var region: view.regions[index] ?? {id: "", name: "", style: {frame: Qt.rect(0, 0, 0, 0)}}
                                        objectName: "stageBox_" + region.id
                                        readonly property rect frame: region.style.frame
                                        z: 1 - frame.width * frame.height
                                        x: stage.width * frame.x
                                        y: stage.height * frame.y
                                        width: stage.width * frame.width
                                        height: stage.height * frame.height

                                        Rectangle {
                                            anchors.fill: parent
                                            color: "transparent"
                                            border.color: Theme.borderStrong
                                            border.width: 1
                                        }
                                        // Its name, on the editor's canvas only.
                                        Text {
                                            x: 3
                                            y: 2
                                            text: box.region.name
                                            color: box.region.id === editor.regionId ? Theme.cued : Theme.textSecondary
                                            font: Theme.fontCaption
                                            style: Text.Outline
                                            styleColor: "black"
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: editor.builtIn ? Qt.ArrowCursor : Qt.SizeAllCursor
                                            onPressed: mouse => {
                                                // A MouseArea takes no focus: out of a field first, so a
                                                // value being typed lands on the box it was typed for.
                                                view.commitPending()
                                                editor.regionId = box.region.id
                                                regionFrame.begin(this, mouse)
                                            }
                                            onPositionChanged: mouse => {
                                                if (!editor.builtIn)
                                                    regionFrame.drag(this, mouse, regionFrame.allEdges)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        // The region's frame: drag inside to move it, a handle to resize it. Its
                        // handles sit above a stage template's boxes; moving one is the boxes' own
                        // job, so a smaller box inside the selected one can still be pressed.
                        Item {
                            id: regionFrame
                            objectName: "regionFrame"
                            readonly property var frame: view.style.frame ?? {x: 0, y: 0, w: 1, h: 1}
                            x: stage.width * frame.x
                            y: stage.height * frame.y
                            width: stage.width * frame.w
                            height: stage.height * frame.h
                            enabled: !editor.builtIn
                            readonly property int allEdges: Qt.LeftEdge | Qt.TopEdge | Qt.RightEdge | Qt.BottomEdge

                            property rect dragStart
                            property point pressAt

                            // In window coordinates, so the preview re-centring mid-drag doesn't move the frame.
                            function begin(area, mouse) {
                                dragStart = Qt.rect(frame.x, frame.y, frame.w, frame.h)
                                pressAt = area.mapToItem(null, mouse.x, mouse.y)
                            }
                            function drag(area, mouse, edges) {
                                const p = area.mapToItem(null, mouse.x, mouse.y)
                                editor.dragFrame(dragStart, edges, (p.x - pressAt.x) / stage.width, (p.y - pressAt.y) / stage.height)
                            }

                            Rectangle {
                                anchors.fill: parent
                                color: "transparent"
                                border.color: Theme.cued
                                border.width: 1
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: !view.stageKind
                                cursorShape: Qt.SizeAllCursor
                                onPressed: mouse => regionFrame.begin(this, mouse)
                                onPositionChanged: mouse => regionFrame.drag(this, mouse, regionFrame.allEdges)
                            }
                            Repeater {
                                model: [
                                    {edges: Qt.LeftEdge | Qt.TopEdge, fx: 0, fy: 0, cursor: Qt.SizeFDiagCursor},
                                    {edges: Qt.TopEdge, fx: 0.5, fy: 0, cursor: Qt.SizeVerCursor},
                                    {edges: Qt.RightEdge | Qt.TopEdge, fx: 1, fy: 0, cursor: Qt.SizeBDiagCursor},
                                    {edges: Qt.RightEdge, fx: 1, fy: 0.5, cursor: Qt.SizeHorCursor},
                                    {edges: Qt.RightEdge | Qt.BottomEdge, fx: 1, fy: 1, cursor: Qt.SizeFDiagCursor},
                                    {edges: Qt.BottomEdge, fx: 0.5, fy: 1, cursor: Qt.SizeVerCursor},
                                    {edges: Qt.LeftEdge | Qt.BottomEdge, fx: 0, fy: 1, cursor: Qt.SizeBDiagCursor},
                                    {edges: Qt.LeftEdge, fx: 0, fy: 0.5, cursor: Qt.SizeHorCursor}
                                ]
                                delegate: Rectangle {
                                    id: handle
                                    required property var modelData
                                    width: 10
                                    height: 10
                                    x: regionFrame.width * modelData.fx - width / 2
                                    y: regionFrame.height * modelData.fy - height / 2
                                    color: Theme.cued
                                    MouseArea {
                                        anchors.fill: parent
                                        anchors.margins: -4
                                        cursorShape: handle.modelData.cursor
                                        onPressed: mouse => regionFrame.begin(this, mouse)
                                        onPositionChanged: mouse => regionFrame.drag(this, mouse, handle.modelData.edges)
                                    }
                                }
                            }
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
                enabled: !editor.builtIn
                contentWidth: availableWidth

                ColumnLayout {
                    width: parent.width
                    spacing: Theme.sm

                    // A stage template's boxes: what the selected one shows, and adding or removing one.
                    ColumnLayout {
                        visible: view.stageKind
                        Layout.fillWidth: true
                        spacing: Theme.sm
                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.sm
                            Label { text: "Box"; color: Theme.textPrimary; font.bold: true; Layout.fillWidth: true }
                            VButton {
                                id: addBox
                                objectName: "addStageBox"
                                compact: true
                                iconName: "plus"
                                text: "Add box"
                                onClicked: addBoxMenu.popup(addBox, 0, addBox.height)
                            }
                            VIconButton {
                                objectName: "removeStageBox"
                                iconName: "trash"
                                tooltipText: "Delete box"
                                danger: true
                                enabled: view.regions.length > 1
                                onClicked: editor.removeRegion()
                            }
                        }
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
                        Menu {
                            id: addBoxMenu
                            padding: Theme.xs
                            background: Rectangle {
                                implicitWidth: 180
                                radius: Theme.radiusMd
                                color: Theme.bgElevated
                                border.width: 1
                                border.color: Theme.borderDefault
                            }
                            Repeater {
                                model: editor.sources
                                delegate: MenuItem {
                                    id: sourceItem
                                    required property var modelData
                                    objectName: "addStageBox_" + modelData.source
                                    implicitHeight: 28
                                    text: modelData.name
                                    font: Theme.fontBody
                                    contentItem: Text {
                                        text: sourceItem.text
                                        font: sourceItem.font
                                        color: sourceItem.highlighted ? Theme.textPrimary : Theme.textSecondary
                                        verticalAlignment: Text.AlignVCenter
                                    }
                                    background: Rectangle {
                                        radius: Theme.radiusSm
                                        color: sourceItem.highlighted ? Theme.bgSurfaceHover : "transparent"
                                    }
                                    onTriggered: editor.addRegion(modelData.source)
                                }
                            }
                        }
                    }

                    RegionStyleControls {
                        id: regionControls
                        Layout.fillWidth: true
                        style: view.style
                        regions: view.regions
                        regionId: editor.regionId
                        onRegionChosen: id => editor.regionId = id
                        onEdited: (path, value) => editor.setStyle(regionControls.nested(path, value))
                    }

                    // A lyrics template's safe area and transitions. The stage draws boxes on
                    // the whole screen, without transitions.
                    ColumnLayout {
                        visible: !view.stageKind
                        Layout.fillWidth: true
                        spacing: Theme.sm
                        Label { text: "Safe area (each side)"; color: Theme.textPrimary; font.bold: true; Layout.topMargin: Theme.sm }
                        // Two to a row when the panel is narrow.
                        GridLayout {
                            columns: regionProperties.availableWidth >= 440 ? 4 : 2
                            columnSpacing: 6
                            Label { text: "Sides"; color: Theme.textPrimary }
                            PercentField { objectName: "safeAreaX"; to: Math.round(editor.maxSafeArea * 1000); fraction: editor.safeAreaX; onFractionEdited: f => editor.setSafeArea(f, editor.safeAreaY) }
                            Label { text: "Top, bottom"; color: Theme.textPrimary }
                            PercentField { objectName: "safeAreaY"; to: Math.round(editor.maxSafeArea * 1000); fraction: editor.safeAreaY; onFractionEdited: f => editor.setSafeArea(editor.safeAreaX, f) }
                        }

                        Label { text: "Transitions"; color: Theme.textPrimary; font.bold: true; Layout.topMargin: Theme.sm }
                        TransitionControls {
                            objectName: "contentTransition"
                            label: "Text"
                            maxMs: editor.maxTransitionMs
                            transition: editor.transitions.content
                            onEdited: change => editor.setTransition("content", change)
                        }
                        TransitionControls {
                            objectName: "backgroundTransition"
                            label: "Background"
                            maxMs: editor.maxTransitionMs
                            transition: editor.transitions.background
                            onEdited: change => editor.setTransition("background", change)
                        }
                        Label {
                            Layout.fillWidth: true
                            text: "Saved with the template. The background transition is used when the background is picked, cleared, or shown again."
                            wrapMode: Text.WordWrap
                            color: Theme.textSecondary
                        }
                    }
                }
            }
        }
    }
}
