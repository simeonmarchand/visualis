pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Theme mode's canvas (#94, #554). It shows the template through EditorCanvas, with the selected
// box's frame over it. A stage template shows as the stage draws it (#161), with an outline and a
// caption for each box. Pressing a box selects it and starts a drag. ThemeView handles the keys.
EditorCanvas {
    id: canvas
    objectName: "templateCanvas"

    required property TemplateEditor editor
    // The editor's boxes, read once per change because each read of editor.regions builds a new list.
    property var regions: []
    // Whether a resize keeps the box's aspect ratio (#400). The Box tab shares this setting.
    property bool aspectLocked: false

    readonly property bool stageKind: editor.kind === "stage"
    readonly property bool dragging: regionFrame.dragging
    readonly property rect dragFrame: regionFrame.dragFrame

    // Whether the live slide or the stage draws with this template (#578).
    readonly property bool onSlide: LiveTemplates.ids.includes(editor.templateId)
    readonly property bool onStage: stageKind && StageLayout.drawnId === editor.templateId
    // Whether the audience, or the livestream's viewers, see the live slide.
    readonly property bool slideSeen: LiveMark.onScreen || LiveMark.state === LiveMark.Stream
    // What the bar says about an edit. A built-in template can't be edited.
    readonly property string changes: editor.builtIn ? ""
                                    : onStage || LiveTemplates.editsReachLive ? ". Changes show at once."
                                    : ". Changes don't show yet."

    // Takes a box's id and returns its right-click menu.
    required property var boxMenuFor

    // A press on a box or its frame, before the drag starts.
    signal boxPicked(string regionId)

    function cancelDrag() {
        regionFrame.cancelDrag()
    }

    problems: [editor.error].concat(editor.warnings).filter(s => s !== "").join("\n")
    note: editor.builtIn ? "The built-in template can't be changed. Duplicate it to make one you can." : ""
    onScreenBar.text: {
        if (onStage)
            return "On the stage now" + changes
        if (!onSlide)
            return ""
        if (!slideSeen)
            return "Used by the live slide, but " + LiveMark.offScreenReason
        return (LiveMark.onScreen ? "Used on screen now" : "Used on the livestream now") + changes
    }
    onScreenBar.detail: {
        if (onStage || !onSlide || !slideSeen || editor.builtIn)
            return ""
        if (!LiveTemplates.editsReachLive)
            return "What's live stays as it is until something else goes live."
        if (LiveTemplates.ids[0] !== editor.templateId)
            return "The live reading uses only its reference box."
        // LiveState changes the background only when a slide goes live.
        return LiveTemplates.backgroundId === editor.templateId ? "A new background shows with the next slide." : ""
    }
    onScreenBar.lit: onStage || LiveMark.onScreen
    safeAreaX: editor.safeAreaX
    safeAreaY: editor.safeAreaY
    frame: regionFrame.dragFrame
    turn: regionFrame.turn
    frameSelected: true   // a template always has a box selected
    panEnabled: !regionFrame.dragging

    screenItems: Item {
        id: screen
        objectName: "templatePreview"
        anchors.fill: parent

        // A lyrics template shows the sample text over the template's background. If it has none,
        // the text is over the audience's current background, if any. The preview loads only while
        // it's visible, so dragging a stage box doesn't render it on every move.
        Loader {
            anchors.fill: parent
            active: !canvas.stageKind
            sourceComponent: SlideImage {
                content: canvas.editor.preview
                outputAspect: canvas.aspect
                backdrop: false   // the canvas is the screen
                liveBackground: canvas.editor.backgroundId === ""
                backgroundColor: canvas.editor.backgroundId.startsWith("#") ? canvas.editor.backgroundId : ""
                backgroundAsset: MediaLibrary.revision >= 0 && canvas.editor.backgroundId !== "" && backgroundColor === ""
                                 ? MediaLibrary.asset(canvas.editor.backgroundId) : {}
                // It draws only the main region.
                frameOverride: regionFrame.dragging && canvas.editor.regionId === "main"
                               ? regionFrame.dragFrame : Qt.rect(0, 0, 0, 0)
            }
        }

        // A stage template as the stage draws it, with sample text. It leaves out a hidden box, but
        // that box's outline and caption still show above.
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
                    message: "Wrap up by {clock}",
                    video_time_left: "1:42",
                    item_time: "3:10 / 5:00",
                    // A picture box shows the name of what it draws here.
                    current_slide_image: "Current slide image",
                    next_slide_image: "Next slide image",
                    audience_output: "Audience output"
                })
                timerText: "5:00"
                hasSlide: true
                frameOverrideRegionId: canvas.editor.regionId
                frameOverride: regionFrame.dragging ? regionFrame.dragFrame : Qt.rect(0, 0, 0, 0)
            }
        }
    }

    // Pressing a box selects it and starts a drag. Smaller boxes stack higher, so a press goes to the
    // smallest box under it, and a box inside another can still be picked. The model is the number of
    // boxes and not `regions`, which is a new list after every edit. This keeps the delegates, and
    // the press being dragged, across edits.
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
                                                                            style: {frame: Qt.rect(0, 0, 0, 0), rotation: 0}}
                    readonly property bool hidden: region.hidden
                    readonly property bool selected: region.id === canvas.editor.regionId
                    readonly property rect frame: regionFrame.dragging && selected ? regionFrame.dragFrame : region.style.frame
                    // The upright rectangle around the box as drawn (#401), in pixels.
                    readonly property real turn: region.style.rotation
                    readonly property real turnCos: Math.abs(Math.cos(turn * Math.PI / 180))
                    readonly property real turnSin: Math.abs(Math.sin(turn * Math.PI / 180))
                    readonly property real drawnWidth: width * turnCos + height * turnSin
                    readonly property real drawnHeight: width * turnSin + height * turnCos

                    objectName: "stageBox_" + region.id
                    // Shown boxes stack above every hidden box, so a shown box gets the press where
                    // they overlap. A hidden box gets a press only where no shown box covers it.
                    z: (hidden ? 1 : 2) - frame.width * frame.height
                    x: boxes.width * frame.x
                    y: boxes.height * frame.y
                    width: boxes.width * frame.width
                    height: boxes.height * frame.height

                    Rectangle {
                        objectName: "stageOutline_" + box.region.id
                        anchors.fill: parent
                        rotation: box.turn
                        color: "transparent"
                        border.color: Theme.borderStrong
                        border.width: 1
                        opacity: box.hidden ? 0.5 : 1
                    }
                    // The box's caption is above the box as drawn, as in ProPresenter, and shows only on
                    // the editor's canvas (#522). It stays upright when the box is turned (#401). It can
                    // overlap the box above or extend past the screen's edge.
                    Text {
                        objectName: "stageCaption_" + box.region.id
                        x: (box.width - box.drawnWidth) / 2
                        y: (box.height - box.drawnHeight) / 2 - height - 1
                        // A narrow box's caption is at least 80 px wide, but it doesn't extend past
                        // the space around the screen.
                        width: Math.max(box.drawnWidth, Math.min(80, boxes.width + canvas.margin - box.x - x))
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
                        rotation: box.turn
                        preventStealing: true   // from the canvas, which pans while zoomed in
                        cursorShape: canvas.editor.builtIn ? Qt.ArrowCursor : Qt.SizeAllCursor
                        onPressed: mouse => {
                            // This comes before the drag reads which box is selected.
                            canvas.boxPicked(box.region.id)
                            regionFrame.beginDrag(boxArea, mouse.x, mouse.y)
                        }
                        onPositionChanged: mouse => regionFrame.updateDrag(boxArea, mouse.x, mouse.y,
                                                                           regionFrame.allEdges, mouse.modifiers)
                        onReleased: regionFrame.endDrag()
                        onCanceled: regionFrame.cancelDrag()
                    }
                    MenuTarget {
                        objectName: "boxMenuTarget_" + box.region.id
                        anchors.fill: parent
                        rotation: box.turn
                        key: "box:" + box.region.id
                        menuFor: () => canvas.boxMenuFor(box.region.id)
                        markRadius: 0
                    }
                }
            }
        }
    }

    Loader {
        anchors.fill: parent
        active: !canvas.stageKind
        sourceComponent: CanvasBoxMenus {
            content: canvas.editor.preview
            selectedId: canvas.editor.regionId
            boxMenuFor: canvas.boxMenuFor
        }
    }

    // The selected box's frame. Dragging inside it moves the box, and dragging a handle resizes it.
    // The handles are above a stage template's boxes. Those boxes handle their own moves, so a smaller
    // box inside the selected one can still be pressed. The template changes once, on release.
    RegionFrameOverlay {
        id: regionFrame
        objectName: "regionFrame"
        artboard: canvas.artboard
        frame: {
            const f = canvas.editor.style.frame
            return f ? Qt.rect(f.x, f.y, f.w, f.h) : Qt.rect(0, 0, 1, 1)
        }
        turn: canvas.editor.style.rotation ?? 0
        preview: canvas.editor.previewDragFrame
        commit: canvas.editor.dragFrame
        snapEnabled: canvas.guidesVisible
        aspectLocked: canvas.aspectLocked
        // Include the shape, because the pixels dragged so far are a different share of a canvas of another shape.
        dragKey: canvas.editor.templateId + "|" + canvas.editor.regionId + "|" + canvas.aspect
        minimumSize: 0   // on a stage box's outline, whatever its size
        enabled: !canvas.editor.builtIn
        moveEnabled: !canvas.stageKind
        onDragStarting: canvas.boxPicked(canvas.editor.regionId)
    }
}
