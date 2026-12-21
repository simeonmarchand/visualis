pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Theme mode's canvas (#94, #554): the template through EditorCanvas, with the selected box's
// frame over it. A stage template shows as the stage draws it (#161), with an outline and caption
// per box: press one to select and drag it. ThemeView handles the keys.
EditorCanvas {
    id: canvas
    objectName: "templateCanvas"

    required property TemplateEditor editor
    // The editor's boxes, read once per change: each read of editor.regions builds the list anew.
    property var regions: []
    // Whether a resize keeps the box's aspect ratio (#400). The Box tab shares this setting.
    property bool aspectLocked: false

    readonly property bool stageKind: editor.kind === "stage"
    readonly property bool dragging: regionFrame.dragging
    readonly property rect dragFrame: regionFrame.dragFrame

    // A press on a box or its frame, before the drag starts.
    signal boxPicked(string regionId)

    function cancelDrag() {
        regionFrame.cancelDrag()
    }

    problems: [editor.error].concat(editor.warnings).filter(s => s !== "").join("\n")
    note: editor.builtIn ? "The built-in template can't be changed. Duplicate it to make one you can." : ""
    safeAreaX: editor.safeAreaX
    safeAreaY: editor.safeAreaY
    frame: regionFrame.dragFrame
    frameSelected: true   // a template always has a box selected
    panEnabled: !regionFrame.dragging

    screenItems: Item {
        id: screen
        objectName: "templatePreview"
        anchors.fill: parent

        // A lyrics template shows the sample text over the template's background, else over the
        // audience's current background, if any. It loads only while visible, so dragging a stage
        // box doesn't render the lyrics preview on every move.
        Loader {
            anchors.fill: parent
            active: !canvas.stageKind
            sourceComponent: SlideImage {
                content: canvas.editor.preview
                backdrop: false   // the canvas is the screen
                liveBackground: canvas.editor.backgroundId === ""
                backgroundColor: canvas.editor.backgroundId.startsWith("#") ? canvas.editor.backgroundId : ""
                backgroundStill: MediaLibrary.revision >= 0 && canvas.editor.backgroundId !== "" && backgroundColor === ""
                                 ? MediaLibrary.asset(canvas.editor.backgroundId).thumbnail ?? "" : ""
                // It draws only the main region.
                frameOverride: regionFrame.dragging && canvas.editor.regionId === "main"
                               ? regionFrame.dragFrame : Qt.rect(0, 0, 0, 0)
            }
        }

        // A stage template as the stage draws it, with sample text. It leaves out a hidden box,
        // whose outline and caption still show above.
        Loader {
            anchors.fill: parent
            active: canvas.stageKind
            sourceComponent: StageRegions {
                id: stagePreview
                objectName: "stageTemplatePreview"
                regions: canvas.regions.filter(r => !r.hidden)
                backgroundColor: canvas.editor.backgroundColor
                texts: ({
                    current_slide: canvas.editor.sampleText,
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
                frameOverrideRegionId: canvas.editor.regionId
                frameOverride: regionFrame.dragging ? regionFrame.dragFrame : Qt.rect(0, 0, 0, 0)
            }
        }
    }

    // Pressing a box selects it and drags it. Smaller boxes stack higher, so the smallest box under
    // a press gets it and one inside another can still be picked. By count, not by `regions`, which
    // is a new list after every edit: the delegates, and the press being dragged, stay.
    Loader {
        anchors.fill: parent
        active: canvas.stageKind
        sourceComponent: Item {
            id: boxes
            Repeater {
                model: canvas.regions.length
                delegate: Item {
                    id: box
                    required property int index
                    readonly property var region: canvas.regions[index] ?? {id: "", name: "", caption: "", hidden: false,
                                                                            style: {frame: Qt.rect(0, 0, 0, 0)}}
                    readonly property bool hidden: region.hidden
                    readonly property bool selected: region.id === canvas.editor.regionId
                    readonly property rect frame: regionFrame.dragging && selected ? regionFrame.dragFrame : region.style.frame

                    objectName: "stageBox_" + region.id
                    // Shown boxes stack above every hidden box, so a shown box gets the press where
                    // they overlap. A hidden box gets a press only where no shown box covers it.
                    z: (hidden ? 1 : 2) - frame.width * frame.height
                    x: boxes.width * frame.x
                    y: boxes.height * frame.y
                    width: boxes.width * frame.width
                    height: boxes.height * frame.height

                    Rectangle {
                        anchors.fill: parent
                        color: "transparent"
                        border.color: Theme.borderStrong
                        border.width: 1
                        opacity: box.hidden ? 0.5 : 1
                    }
                    // The box's caption sits above the box, as in ProPresenter, on the editor's canvas
                    // only (#522). It can overlap the box above or extend past the screen's edge.
                    Text {
                        objectName: "stageCaption_" + box.region.id
                        x: 0
                        y: -height - 1
                        // At least 80 px for a narrow box, but not past the space around the screen.
                        width: Math.max(box.width, Math.min(80, boxes.width + canvas.margin - box.x))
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
                        preventStealing: true   // from the canvas, which pans while zoomed in
                        cursorShape: canvas.editor.builtIn ? Qt.ArrowCursor : Qt.SizeAllCursor
                        onPressed: mouse => {
                            // Before the drag reads which box is selected.
                            canvas.boxPicked(box.region.id)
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

    // The selected box's frame: drag inside to move it, a handle to resize it. Its handles sit above
    // a stage template's boxes; moving one is the boxes' own job, so a smaller box inside the
    // selected one can still be pressed. The template changes once, on release.
    RegionFrameOverlay {
        id: regionFrame
        objectName: "regionFrame"
        artboard: canvas.artboard
        frame: {
            const f = canvas.editor.style.frame
            return f ? Qt.rect(f.x, f.y, f.w, f.h) : Qt.rect(0, 0, 1, 1)
        }
        preview: canvas.editor.previewDragFrame
        commit: canvas.editor.dragFrame
        snapEnabled: canvas.guidesVisible
        aspectLocked: canvas.aspectLocked
        dragKey: canvas.editor.templateId + "|" + canvas.editor.regionId
        minimumSize: 0   // on a stage box's outline, whatever its size
        enabled: !canvas.editor.builtIn
        moveEnabled: !canvas.stageKind
        onDragStarting: canvas.boxPicked(canvas.editor.regionId)
    }
}
