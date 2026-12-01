pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Theme mode: edit templates (#94, plan 5.4). The list, then a preview at the audience's shape
// over the live background, then the selected region's look and place. Drag the frame or its
// handles on the preview to place the region. Every change saves on its own.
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

    readonly property var style: editor.style

    Dialog {
        id: confirmDelete
        objectName: "confirmDeleteTemplate"
        title: "Delete \"" + editor.name + "\"?"
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        standardButtons: Dialog.Yes | Dialog.Cancel
        Label { text: "Songs using it show with the built-in template instead." }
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
            VSectionHeader {
                Layout.fillWidth: true
                title: "Lyrics"
                iconName: "type"

                RowLayout {
                    objectName: "templateActions"
                    spacing: Theme.xs
                    VIconButton {
                        objectName: "newTemplateButton"
                        iconName: "plus"
                        tooltipText: "New template"
                        onClicked: {
                            view.commitPending()
                            editor.create("New template")
                        }
                    }
                    VIconButton {
                        objectName: "duplicateTemplateButton"
                        iconName: "copy"
                        tooltipText: "Duplicate"
                        onClicked: {
                            view.commitPending()
                            editor.duplicate()
                        }
                    }
                    VIconButton {
                        objectName: "deleteTemplateButton"
                        iconName: "trash"
                        tooltipText: "Delete…"
                        danger: true
                        enabled: !editor.builtIn
                        onClicked: confirmDelete.open()
                    }
                }
            }
            ListView {
                objectName: "templateList"
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                model: TemplateLibrary.entries
                delegate: TemplateRow {
                    required property var modelData
                    objectName: "template_" + modelData.id
                    width: ListView.view.width
                    iconName: "type"
                    text: modelData.name + (modelData.builtIn ? " (built in)" : "")
                    selected: modelData.id === editor.templateId
                    onClicked: view.pick(modelData.id)
                }
            }
            // Read-only until the stage editor (#161).
            VSectionHeader {
                Layout.fillWidth: true
                title: "Stage"
                iconName: "monitor"
            }
            ListView {
                objectName: "stageTemplateList"
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, 160)
                clip: true
                interactive: contentHeight > height
                model: TemplateLibrary.stageEntries
                delegate: TemplateRow {
                    required property var modelData
                    objectName: "stageTemplate_" + modelData.id
                    width: ListView.view.width
                    iconName: "monitor"
                    enabled: false
                    text: modelData.name
                }
            }
            Label {
                Layout.fillWidth: true
                text: "Not editable here yet. Pick the stage display's template under Displays."
                wrapMode: Text.WordWrap
                font: Theme.fontCaption
                color: Theme.textSecondary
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
                        readonly property real fit: Math.min(stageArea.width, stageArea.height * view.aspect)
                        width: fit
                        height: fit / view.aspect
                        anchors.centerIn: parent
                        color: Theme.canvasBlack
                        clip: true

                        // What's on the audience's background now, if anything.
                        BackgroundView { anchors.fill: parent }
                        AudienceLyrics {
                            anchors.fill: parent
                            content: editor.preview
                            showsLive: false
                        }

                        // The safe area: a guide only, not drawn on the outputs.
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

                        // The region's frame: drag inside to move it, a handle to resize it.
                        Item {
                            id: regionFrame
                            objectName: "regionFrame"
                            readonly property var frame: view.style.frame ?? {x: 0, y: 0, w: 1, h: 1}
                            x: stage.width * frame.x
                            y: stage.height * frame.y
                            width: stage.width * frame.w
                            height: stage.height * frame.h
                            enabled: !editor.builtIn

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
                                cursorShape: Qt.SizeAllCursor
                                onPressed: mouse => regionFrame.begin(this, mouse)
                                onPositionChanged: mouse => regionFrame.drag(this, mouse, Qt.LeftEdge | Qt.TopEdge | Qt.RightEdge | Qt.BottomEdge)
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

                    RegionStyleControls {
                        id: regionControls
                        Layout.fillWidth: true
                        style: view.style
                        regions: editor.regions
                        regionId: editor.regionId
                        onRegionChosen: id => editor.regionId = id
                        onEdited: (path, value) => editor.setStyle(regionControls.nested(path, value))
                    }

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
