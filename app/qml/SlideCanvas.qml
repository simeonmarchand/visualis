pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Edit mode's center interactive WYSIWYG slide canvas (#178):
// - Zoomable 16:9 (or audience aspect) artboard over a dark surround + optional checkerboard
// - 8-handle direct drag & resize with Photoshop-style magnetic horizontal/vertical center snapping
// - Double-click (or Return) inline WYSIWYG text editing with Cmd+Return slide split
// - Bottom status bar with live reference-pixel X/Y/W/H readout, Centered badge, overlays & zoom
FocusScope {
    id: canvas
    objectName: "editStagePreview"

    Rectangle {
        anchors.fill: parent
        color: Theme.bgSurfaceHover
    }

    required property SlideSession session
    property real aspect: 16 / 9
    property var activeSlide: null
    property int activeSlideIndex: -1
    property bool objectSelected: false
    property string problems: ""
    property slideContent emptyContent

    readonly property bool editingText: _editingKey !== ""
    property string _editingKey: ""

    // Visual overlays & zoom state.
    property bool checkerboardVisible: true
    property bool guidesVisible: true
    property bool gridVisible: false
    // 0 means Fit; positive values are exact zoom multipliers against refWidth x refHeight.
    property real zoomScale: 0

    // Live magnetic center-snap & local drag preview state (avoids rebuilding SlideStrip mid-drag).
    property bool dragging: false
    property bool snapX: false
    property bool snapY: false
    property rect _dragFrame: Qt.rect(0.06, 0.08, 0.88, 0.84)
    property bool _dragIsMove: false
    // What a drag edits: the slide, region and selection when it began. A save landing
    // mid-drag refreshes previewSlides and signals selectionChanged with all three the same,
    // and mustn't cancel it.
    property string _dragTarget: ""
    function dragTarget(): string {
        return (canvas.activeSlide ? canvas.activeSlide.key : "") + "|" + canvas.session.regionId
               + "|" + canvas.session.selectedKeys.join(",")
    }

    // Soft ~5 screen-px center snap thresholds on BOTH axes regardless of aspect ratio or zoom.
    readonly property real screenSnapThresholdX: Math.min(0.0085, Math.max(0.003, 5.0 / Math.max(1, slideArtboard.width)))
    readonly property real screenSnapThresholdY: Math.min(0.015, Math.max(0.005, 5.0 / Math.max(1, slideArtboard.height)))

    signal beforeMutate()
    signal objectPicked(string regionId)
    signal objectCleared()
    signal selectionCleared()
    signal focusCanvasRequested()

    readonly property int refWidth: Math.max(1, Math.round(1080 * canvas.aspect))
    readonly property int refHeight: 1080

    readonly property var activeRegionContent: {
        if (!canvas.activeSlide || !canvas.activeSlide.content)
            return null
        const regs = canvas.activeSlide.content.regions
        return regs[canvas.session.regionId] ?? regs.main ?? null
    }

    readonly property rect activeFrame: {
        if (canvas.dragging)
            return canvas._dragFrame
        if (canvas.session.selectedKeys.length > 0 && canvas.session.slideStyle && canvas.session.slideStyle.frame) {
            const f = canvas.session.slideStyle.frame
            return Qt.rect(f.x, f.y, f.w, f.h)
        }
        if (canvas.activeRegionContent && canvas.activeRegionContent.style)
            return canvas.activeRegionContent.style.frame
        return Qt.rect(canvas.session.safeAreaX, canvas.session.safeAreaY,
                       1 - 2 * canvas.session.safeAreaX, 1 - 2 * canvas.session.safeAreaY)
    }

    readonly property bool isHorizontallyCentered: Math.abs((activeFrame.x + activeFrame.width / 2) - 0.5) < 0.0002
    readonly property bool isVerticallyCentered: Math.abs((activeFrame.y + activeFrame.height / 2) - 0.5) < 0.0002

    readonly property real fitScale: {
        const pad = 28
        const availW = Math.max(120, stageViewport.width - pad * 2)
        const availH = Math.max(80, stageViewport.height - pad * 2)
        return Math.min(availW / canvas.refWidth, availH / canvas.refHeight)
    }
    readonly property real effectiveScale: zoomScale > 0 ? zoomScale : fitScale

    function startInlineEdit() {
        if (!canvas.activeSlide || canvas.session.regionId !== "main" || !canvas.session.slidesEditable)
            return
        if (canvas.session.selectedKeys.length === 0) {
            canvas.beforeMutate()
            canvas.session.selectSlide(canvas.activeSlide.key, false)
        }
        canvas.objectPicked("main")
        canvas._editingKey = canvas.activeSlide.key
        inlineEditor.text = canvas.activeSlide.text
        inlineEditor.forceActiveFocus()
        inlineEditor.cursorPosition = inlineEditor.length
    }

    function commitInlineEdit() {
        if (canvas._editingKey === "")
            return
        const key = canvas._editingKey
        const nextText = inlineEditor.text
        canvas._editingKey = ""
        inlineEditor.focus = false
        canvas.session.setSlideText(key, nextText)
    }

    function splitInlineAtCursor() {
        if (canvas._editingKey === "")
            return
        const key = canvas._editingKey
        const cursor = inlineEditor.cursorPosition
        const nextText = inlineEditor.text
        canvas._editingKey = ""
        inlineEditor.focus = false
        canvas.session.splitSlideText(key, nextText, cursor)
        canvas.focusCanvasRequested()
    }

    function nudge(dxPx: real, dyPx: real) {
        if (!canvas.objectSelected || canvas.editingText || canvas.session.selectedKeys.length === 0)
            return
        canvas.session.nudgeSlideFrame(dxPx / canvas.refWidth, dyPx / canvas.refHeight, false)
    }

    // If the operator switches slides, clears object selection, or switches regions while editing
    // or dragging, commit outgoing inline text and cancel any in-progress drag cleanly.
    onActiveSlideChanged: {
        if (canvas.dragging && canvas.dragTarget() !== canvas._dragTarget)
            regionBox.endDrag(false)
        if (canvas._editingKey !== "" && (!canvas.activeSlide || canvas.activeSlide.key !== canvas._editingKey))
            commitInlineEdit()
    }
    onObjectSelectedChanged: {
        if (!canvas.objectSelected && canvas.dragging)
            regionBox.endDrag(false)
        if (!canvas.objectSelected && canvas.editingText)
            commitInlineEdit()
    }
    Connections {
        target: canvas.session
        function onSelectionChanged() {
            if (canvas.dragging && canvas.dragTarget() !== canvas._dragTarget)
                regionBox.endDrag(false)
            if (canvas.editingText && canvas.session.regionId !== "main")
                canvas.commitInlineEdit()
        }
    }

    // Canvas keyboard interactions (scoped to SlideCanvas focus so inspector inputs are untouched).
    Keys.onPressed: event => {
        if (canvas.editingText || !canvas.session.loaded)
            return
        if (canvas.dragging) {
            if (event.key === Qt.Key_Escape) {
                regionBox.endDrag(false)
                event.accepted = true
            }
            return
        }
        const hasMod = (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) !== 0
        if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && !hasMod) {
            if (canvas.objectSelected) {
                canvas.startInlineEdit()
                event.accepted = true
            }
        } else if ((event.key === Qt.Key_Left || event.key === Qt.Key_Right
                    || event.key === Qt.Key_Up || event.key === Qt.Key_Down) && !hasMod) {
            if (canvas.objectSelected) {
                const step = (event.modifiers & Qt.ShiftModifier) ? 10 : 1
                const dx = event.key === Qt.Key_Left ? -step : (event.key === Qt.Key_Right ? step : 0)
                const dy = event.key === Qt.Key_Up ? -step : (event.key === Qt.Key_Down ? step : 0)
                canvas.nudge(dx, dy)
                event.accepted = true
            }
        } else if (event.key === Qt.Key_Escape) {
            if (canvas.objectSelected) {
                canvas.objectCleared()
                event.accepted = true
            } else if (canvas.session.selectedKeys.length > 0) {
                canvas.selectionCleared()
                event.accepted = true
            }
        }
    }

    Menu {
        id: zoomMenu
        background: Rectangle {
            implicitWidth: 130
            radius: Theme.radiusMd
            color: Theme.bgElevated
            border.width: 1
            border.color: Theme.borderDefault
        }
        MenuItem { text: "Fit"; onTriggered: canvas.zoomScale = 0 }
        MenuSeparator {}
        MenuItem { text: "50%"; onTriggered: canvas.zoomScale = 0.5 }
        MenuItem { text: "75%"; onTriggered: canvas.zoomScale = 0.75 }
        MenuItem { text: "100%"; onTriggered: canvas.zoomScale = 1.0 }
        MenuItem { text: "125%"; onTriggered: canvas.zoomScale = 1.25 }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            visible: problemLabel.visible
            implicitHeight: problemLabel.implicitHeight + Theme.sm * 2
            color: Theme.bgWindow

            Label {
                id: problemLabel
                objectName: "editorProblems"
                anchors.fill: parent
                anchors.margins: Theme.sm
                visible: text !== ""
                text: canvas.problems
                wrapMode: Text.WordWrap
                color: Theme.cued
            }
        }

        Flickable {
            id: stageViewport
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            contentWidth: Math.max(width, slideArtboard.width + 56)
            contentHeight: Math.max(height, slideArtboard.height + 56)
            interactive: (contentWidth > width || contentHeight > height) && !canvas.dragging && !canvas.editingText
            ScrollBar.vertical: VScrollBar {}
            ScrollBar.horizontal: VScrollBar {}

            Item {
                id: stageContent
                width: stageViewport.contentWidth
                height: stageViewport.contentHeight

                MouseArea {
                    anchors.fill: parent
                    onClicked: {
                        canvas.commitInlineEdit()
                        canvas.selectionCleared()
                        canvas.focusCanvasRequested()
                    }
                }

                Rectangle {
                    id: slideArtboard
                    objectName: "editSlideArtboard"
                    anchors.centerIn: parent
                    width: Math.max(120, Math.round(canvas.refWidth * canvas.effectiveScale))
                    height: Math.max(68, Math.round(canvas.refHeight * canvas.effectiveScale))
                    color: Theme.canvasBlack
                    border.width: 1
                    border.color: Theme.borderDefault
                    // Keep clip on artboardContent so resize handles at canvas edges are never clipped.
                    clip: false

                    Item {
                        id: artboardContent
                        anchors.fill: parent
                        clip: true

                        // Optional subtle transparency checkerboard (dark ProPresenter style).
                        Canvas {
                            id: checkerboard
                            objectName: "canvasCheckerboard"
                            anchors.fill: parent
                            visible: canvas.checkerboardVisible
                            onWidthChanged: requestPaint()
                            onHeightChanged: requestPaint()
                            onVisibleChanged: if (visible) requestPaint()
                            onPaint: {
                                const ctx = getContext("2d")
                                const cell = 14
                                ctx.fillStyle = Theme.bgPanel.toString()
                                ctx.fillRect(0, 0, width, height)
                                ctx.fillStyle = Theme.bgSurface.toString()
                                for (let y = 0; y < height; y += cell) {
                                    for (let x = ((Math.floor(y / cell) % 2) * cell); x < width; x += cell * 2)
                                        ctx.fillRect(x, y, cell, cell)
                                }
                            }
                        }

                        // Clicking empty artboard area outside the region box commits text, keeps/activates
                        // the slide, and deselects the object box.
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                canvas.commitInlineEdit()
                                if (canvas.session.selectedKeys.length === 0 && canvas.session.activeSlideKey !== "") {
                                    canvas.beforeMutate()
                                    canvas.session.selectSlide(canvas.session.activeSlideKey, false)
                                }
                                canvas.objectCleared()
                                canvas.focusCanvasRequested()
                            }
                        }

                        // Live rendered slide through AudienceLyrics (hidden while inline editing main).
                        // Moves translate smoothly on GPU; resizes preview via frameOverride with
                        // zero SlideStrip thumbnail rebuilds until mouse release.
                        AudienceLyrics {
                            readonly property bool mainRegionDragging: canvas.dragging && canvas.session.regionId === "main"
                            x: mainRegionDragging && canvas._dragIsMove
                               ? (canvas._dragFrame.x - regionBox.dragStart.x) * artboardContent.width : 0
                            y: mainRegionDragging && canvas._dragIsMove
                               ? (canvas._dragFrame.y - regionBox.dragStart.y) * artboardContent.height : 0
                            width: artboardContent.width
                            height: artboardContent.height
                            visible: !canvas.editingText
                            content: canvas.activeSlide ? canvas.activeSlide.content : canvas.emptyContent
                            frameOverride: mainRegionDragging && !canvas._dragIsMove
                                ? canvas._dragFrame : Qt.rect(0, 0, 0, 0)
                            showsLive: false
                        }

                        // Safe-area guide matching template safeAreaX / safeAreaY.
                        Rectangle {
                            objectName: "canvasSafeAreaGuide"
                            visible: canvas.guidesVisible
                            x: Math.round(parent.width * canvas.session.safeAreaX)
                            y: Math.round(parent.height * canvas.session.safeAreaY)
                            width: Math.round(parent.width * (1 - 2 * canvas.session.safeAreaX))
                            height: Math.round(parent.height * (1 - 2 * canvas.session.safeAreaY))
                            color: "transparent"
                            border.width: 1
                            border.color: Theme.accentMuted
                        }

                        // Optional 3x3 rule-of-thirds + center grid overlay.
                        Item {
                            id: gridOverlay
                            objectName: "canvasGridOverlay"
                            anchors.fill: parent
                            visible: canvas.gridVisible

                            Repeater {
                                model: [1 / 3, 0.5, 2 / 3]
                                delegate: Rectangle {
                                    required property real modelData
                                    x: Math.round(gridOverlay.width * modelData)
                                    y: 0
                                    width: 1
                                    height: gridOverlay.height
                                    color: Math.abs(modelData - 0.5) < 0.01 ? Theme.borderStrong : Theme.borderSubtle
                                }
                            }
                            Repeater {
                                model: [1 / 3, 0.5, 2 / 3]
                                delegate: Rectangle {
                                    required property real modelData
                                    x: 0
                                    y: Math.round(gridOverlay.height * modelData)
                                    width: gridOverlay.width
                                    height: 1
                                    color: Math.abs(modelData - 0.5) < 0.01 ? Theme.borderStrong : Theme.borderSubtle
                                }
                            }
                        }

                        // Photoshop-style magnetic vertical center alignment guide.
                        Rectangle {
                            objectName: "snapGuideX"
                            visible: canvas.guidesVisible && canvas.dragging && canvas.snapX
                            x: Math.round(parent.width / 2)
                            y: 0
                            width: 1.5
                            height: parent.height
                            color: Theme.accent
                            z: 20
                        }

                        // Photoshop-style magnetic horizontal center alignment guide.
                        Rectangle {
                            objectName: "snapGuideY"
                            visible: canvas.guidesVisible && canvas.dragging && canvas.snapY
                            x: 0
                            y: Math.round(parent.height / 2)
                            width: parent.width
                            height: 1.5
                            color: Theme.accent
                            z: 20
                        }

                        // Center crosshair accent dot when snapped on both axes simultaneously.
                        Rectangle {
                            visible: canvas.guidesVisible && canvas.dragging && canvas.snapX && canvas.snapY
                            anchors.centerIn: parent
                            width: 7
                            height: 7
                            radius: 4
                            color: Theme.accent
                            z: 21
                        }
                    }

                    // Interactive text region frame with 8 resize handles and inline WYSIWYG editor.
                    Item {
                        id: regionBox
                        objectName: "canvasRegionBox"
                        visible: canvas.activeSlide !== null
                        x: slideArtboard.width * canvas.activeFrame.x
                        y: slideArtboard.height * canvas.activeFrame.y
                        width: Math.max(16, slideArtboard.width * canvas.activeFrame.width)
                        height: Math.max(16, slideArtboard.height * canvas.activeFrame.height)
                        z: 10

                        property rect dragStart
                        property point pressAt
                        property bool moved: false
                        property bool dragCanceled: false
                        property int lastEdges: 0
                        property real lastDx: 0
                        property real lastDy: 0
                        property bool lastSnapAllowed: true
                        property real lastSnapThresholdX: 0
                        property real lastSnapThresholdY: 0

                        function beginDrag(area: Item, mouseX: real, mouseY: real) {
                            canvas.commitInlineEdit()
                            if (canvas.session.selectedKeys.length === 0 && canvas.activeSlide) {
                                canvas.beforeMutate()
                                canvas.session.selectSlide(canvas.activeSlide.key, false)
                            }
                            canvas.objectPicked(canvas.session.regionId)
                            canvas.focusCanvasRequested()
                            dragStart = canvas.activeFrame
                            canvas._dragFrame = dragStart
                            canvas._dragTarget = canvas.dragTarget()
                            pressAt = area.mapToItem(null, mouseX, mouseY)
                            moved = false
                            dragCanceled = false
                        }

                        function updateDrag(area: Item, mouseX: real, mouseY: real, edges: int, modifiers: int) {
                            if (dragCanceled)
                                return
                            // Switched before the drag got going (the cancel hooks only watch a drag).
                            if (canvas.dragTarget() !== canvas._dragTarget) {
                                endDrag(false)
                                return
                            }
                            const p = area.mapToItem(null, mouseX, mouseY)
                            const dxPx = p.x - pressAt.x
                            const dyPx = p.y - pressAt.y
                            if (!moved && Math.abs(dxPx) < 4 && Math.abs(dyPx) < 4)
                                return
                            const dx = dxPx / slideArtboard.width
                            const dy = dyPx / slideArtboard.height
                            const snapAllowed = canvas.guidesVisible && ((modifiers & Qt.AltModifier) === 0)
                            const threshX = canvas.screenSnapThresholdX
                            const threshY = canvas.screenSnapThresholdY
                            const res = canvas.session.previewDragFrame(
                                dragStart, edges, dx, dy, snapAllowed, threshX, threshY)
                            if (res && res.frame !== undefined) {
                                const allEdges = Qt.LeftEdge | Qt.TopEdge | Qt.RightEdge | Qt.BottomEdge
                                moved = true
                                lastEdges = edges
                                lastDx = dx
                                lastDy = dy
                                lastSnapAllowed = snapAllowed
                                lastSnapThresholdX = threshX
                                lastSnapThresholdY = threshY
                                canvas._dragIsMove = (edges === allEdges)
                                canvas._dragFrame = res.frame
                                canvas.snapX = !!res.snapX
                                canvas.snapY = !!res.snapY
                                canvas.dragging = true
                            }
                        }

                        function endDrag(commit: bool) {
                            const shouldCommit = commit && moved && !dragCanceled
                            const start = dragStart
                            const edges = lastEdges
                            const dx = lastDx
                            const dy = lastDy
                            const snapAllowed = lastSnapAllowed
                            const threshX = lastSnapThresholdX
                            const threshY = lastSnapThresholdY
                            if (!commit)
                                dragCanceled = true
                            canvas.dragging = false
                            canvas._dragIsMove = false
                            canvas.snapX = false
                            canvas.snapY = false
                            moved = false
                            if (shouldCommit) {
                                canvas.session.dragSlideFrame(
                                    start, edges, dx, dy, snapAllowed, threshX, threshY)
                            }
                        }

                        // Subtle bounding frame (always crisp when selected; faint hover cue otherwise).
                        Rectangle {
                            anchors.fill: parent
                            color: canvas.editingText ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.10) : "transparent"
                            border.width: canvas.objectSelected || canvas.editingText ? 1.5 : 1
                            border.color: canvas.editingText ? Theme.cued
                                        : (canvas.objectSelected ? Theme.accent
                                        : (boxArea.containsMouse ? Theme.borderStrong : "transparent"))
                        }

                        // Drag interior to move; double-click to edit slide text inline.
                        MouseArea {
                            id: boxArea
                            anchors.fill: parent
                            enabled: !canvas.editingText && canvas.session.slidesEditable
                            hoverEnabled: true
                            preventStealing: true
                            cursorShape: canvas.objectSelected ? Qt.SizeAllCursor : Qt.PointingHandCursor
                            onPressed: mouse => regionBox.beginDrag(boxArea, mouse.x, mouse.y)
                            onPositionChanged: mouse => {
                                if (pressed)
                                    regionBox.updateDrag(boxArea, mouse.x, mouse.y,
                                                         Qt.LeftEdge | Qt.TopEdge | Qt.RightEdge | Qt.BottomEdge,
                                                         mouse.modifiers)
                            }
                            onReleased: regionBox.endDrag(true)
                            onCanceled: regionBox.endDrag(false)
                            onDoubleClicked: {
                                regionBox.endDrag(false)
                                canvas.startInlineEdit()
                            }
                        }

                        // 8 square resize handles (4 corners + 4 edge midpoints).
                        Repeater {
                            model: [
                                { name: "handle_nw", edges: Qt.LeftEdge | Qt.TopEdge, fx: 0, fy: 0, cursor: Qt.SizeFDiagCursor },
                                { name: "handle_n",  edges: Qt.TopEdge, fx: 0.5, fy: 0, cursor: Qt.SizeVerCursor },
                                { name: "handle_ne", edges: Qt.RightEdge | Qt.TopEdge, fx: 1, fy: 0, cursor: Qt.SizeBDiagCursor },
                                { name: "handle_e",  edges: Qt.RightEdge, fx: 1, fy: 0.5, cursor: Qt.SizeHorCursor },
                                { name: "handle_se", edges: Qt.RightEdge | Qt.BottomEdge, fx: 1, fy: 1, cursor: Qt.SizeFDiagCursor },
                                { name: "handle_s",  edges: Qt.BottomEdge, fx: 0.5, fy: 1, cursor: Qt.SizeVerCursor },
                                { name: "handle_sw", edges: Qt.LeftEdge | Qt.BottomEdge, fx: 0, fy: 1, cursor: Qt.SizeBDiagCursor },
                                { name: "handle_w",  edges: Qt.LeftEdge, fx: 0, fy: 0.5, cursor: Qt.SizeHorCursor }
                            ]
                            delegate: Rectangle {
                                id: handle
                                required property var modelData
                                objectName: modelData.name
                                visible: canvas.objectSelected && !canvas.editingText
                                width: 9
                                height: 9
                                x: regionBox.width * modelData.fx - width / 2
                                y: regionBox.height * modelData.fy - height / 2
                                color: Theme.textOnAccent
                                border.width: 1.5
                                border.color: Theme.accent
                                z: 12

                                MouseArea {
                                    id: handleArea
                                    anchors.fill: parent
                                    anchors.margins: -4
                                    preventStealing: true
                                    cursorShape: handle.modelData.cursor
                                    onPressed: mouse => regionBox.beginDrag(handleArea, mouse.x, mouse.y)
                                    onPositionChanged: mouse => {
                                        if (pressed)
                                            regionBox.updateDrag(handleArea, mouse.x, mouse.y,
                                                                 handle.modelData.edges, mouse.modifiers)
                                    }
                                    onReleased: regionBox.endDrag(true)
                                    onCanceled: regionBox.endDrag(false)
                                }
                            }
                        }

                        // Inline WYSIWYG text editor filling the box so clicks inside never fall through.
                        Item {
                            id: inlineContainer
                            anchors.fill: parent
                            visible: canvas.editingText
                            clip: true

                            readonly property var styleObj: canvas.activeRegionContent ? canvas.activeRegionContent.style : null
                            readonly property int vAlign: styleObj ? styleObj.verticalAlignment : Text.AlignVCenter
                            readonly property real scaledFontPx: Math.max(12, Math.round(slideArtboard.height * (styleObj ? styleObj.maxSize : 0.085)))
                            readonly property real fillPadPx: styleObj && styleObj.fill && styleObj.fill.enabled
                                ? Math.min(Math.round(slideArtboard.height * styleObj.fill.padding),
                                           Math.floor(Math.max(0, Math.min(width, height) - 2) / 2))
                                : 0

                            Rectangle {
                                anchors.fill: parent
                                visible: inlineContainer.styleObj && inlineContainer.styleObj.fill && inlineContainer.styleObj.fill.enabled
                                color: inlineContainer.styleObj && inlineContainer.styleObj.fill ? inlineContainer.styleObj.fill.color : "#000000"
                                opacity: inlineContainer.styleObj && inlineContainer.styleObj.fill
                                         ? inlineContainer.styleObj.opacity * inlineContainer.styleObj.fill.opacity
                                         : 0.6
                                radius: inlineContainer.styleObj && inlineContainer.styleObj.fill
                                        ? Math.round(slideArtboard.height * inlineContainer.styleObj.fill.radius)
                                        : 0
                            }

                            TextEdit {
                                id: inlineEditor
                                objectName: "inlineSlideEditor"
                                anchors.fill: parent
                                anchors.margins: inlineContainer.fillPadPx
                                textFormat: TextEdit.PlainText
                                wrapMode: TextEdit.WordWrap
                                selectByMouse: true
                                horizontalAlignment: inlineContainer.styleObj ? inlineContainer.styleObj.horizontalAlignment : Text.AlignHCenter
                                verticalAlignment: inlineContainer.vAlign
                                color: inlineContainer.styleObj ? inlineContainer.styleObj.color : Theme.textOnAccent
                                opacity: inlineContainer.styleObj ? inlineContainer.styleObj.opacity : 1.0
                                selectionColor: Theme.accent
                                selectedTextColor: Theme.textOnAccent
                                font.family: inlineContainer.styleObj && inlineContainer.styleObj.fontFamily !== "" ? inlineContainer.styleObj.fontFamily : Theme.fontBody.family
                                font.weight: inlineContainer.styleObj ? inlineContainer.styleObj.weight : Font.DemiBold
                                font.italic: inlineContainer.styleObj ? inlineContainer.styleObj.italic : false
                                font.underline: inlineContainer.styleObj ? inlineContainer.styleObj.underline : false
                                font.strikeout: inlineContainer.styleObj ? inlineContainer.styleObj.strikeout : false
                                font.capitalization: inlineContainer.styleObj ? inlineContainer.styleObj.capitalization : Font.MixedCase
                                font.letterSpacing: inlineContainer.scaledFontPx * (inlineContainer.styleObj ? inlineContainer.styleObj.letterSpacing : 0.0)
                                font.pixelSize: inlineContainer.scaledFontPx

                                onActiveFocusChanged: {
                                    if (!activeFocus && canvas.editingText)
                                        canvas.commitInlineEdit()
                                }

                                Keys.onPressed: event => {
                                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                                            && (event.modifiers & Qt.ControlModifier)) {
                                        canvas.splitInlineAtCursor()
                                        event.accepted = true
                                    } else if (event.key === Qt.Key_Escape) {
                                        canvas.commitInlineEdit()
                                        canvas.focusCanvasRequested()
                                        event.accepted = true
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Interactive bottom canvas status bar.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 30
            color: Theme.bgWindow

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Theme.borderSubtle
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.sm
                spacing: Theme.sm

                // Geometry readout (when object selected) or slide position indicator.
                Label {
                    id: geometryReadout
                    objectName: "canvasGeometryReadout"
                    Layout.fillWidth: true
                    text: {
                        if (canvas.objectSelected && canvas.activeSlide) {
                            const f = canvas.activeFrame
                            const px = Math.round(f.x * canvas.refWidth)
                            const py = Math.round(f.y * canvas.refHeight)
                            const pw = Math.round(f.width * canvas.refWidth)
                            const ph = Math.round(f.height * canvas.refHeight)
                            return "X: " + px + "   Y: " + py + "   W: " + pw + "   H: " + ph
                        }
                        const total = canvas.session.previewSlides.length
                        if (total === 0 || !canvas.activeSlide)
                            return "No slides"
                        const group = canvas.activeSlide.groupLabel !== "" ? (" · " + canvas.activeSlide.groupLabel) : ""
                        return "Slide " + (canvas.activeSlideIndex + 1) + " of " + total + group
                    }
                    font: Theme.fontMonoCaption
                    color: Theme.textSecondary
                    elide: Text.ElideRight
                }

                // Centered indicator pill whenever the selected box is centered on H, V, or both.
                Rectangle {
                    objectName: "canvasCenteredBadge"
                    visible: canvas.objectSelected && (canvas.isHorizontallyCentered || canvas.isVerticallyCentered)
                    implicitWidth: centeredLabel.implicitWidth + 12
                    implicitHeight: 18
                    radius: Theme.radiusPill
                    color: Theme.accentMuted
                    border.width: 1
                    border.color: Theme.accent

                    Label {
                        id: centeredLabel
                        anchors.centerIn: parent
                        text: canvas.isHorizontallyCentered && canvas.isVerticallyCentered ? "Centered"
                            : (canvas.isHorizontallyCentered ? "Centered H" : "Centered V")
                        font: Theme.fontCaption
                        color: Theme.accent
                    }
                }

                VIconButton {
                    objectName: "canvasToggleCheckerboard"
                    iconName: "show"
                    compact: true
                    focusPolicy: Qt.NoFocus
                    active: canvas.checkerboardVisible
                    tooltipText: "Transparency grid"
                    onClicked: canvas.checkerboardVisible = !canvas.checkerboardVisible
                }

                VIconButton {
                    objectName: "canvasToggleGuides"
                    iconName: "align-center"
                    compact: true
                    focusPolicy: Qt.NoFocus
                    active: canvas.guidesVisible
                    tooltipText: "Safe area & center snap guides (hold Option to bypass snap)"
                    onClicked: canvas.guidesVisible = !canvas.guidesVisible
                }

                VIconButton {
                    objectName: "canvasToggleGrid"
                    iconName: "sliders"
                    compact: true
                    focusPolicy: Qt.NoFocus
                    active: canvas.gridVisible
                    tooltipText: "Grid overlay"
                    onClicked: canvas.gridVisible = !canvas.gridVisible
                }

                VButton {
                    id: zoomButton
                    objectName: "canvasZoomButton"
                    compact: true
                    focusPolicy: Qt.NoFocus
                    variant: "ghost"
                    text: canvas.zoomScale <= 0
                        ? ("Fit · " + Math.round(canvas.effectiveScale * 100) + "%")
                        : (Math.round(canvas.zoomScale * 100) + "%")
                    onClicked: zoomMenu.popup(zoomButton, 0, -zoomMenu.implicitHeight)
                }
            }
        }
    }
}
