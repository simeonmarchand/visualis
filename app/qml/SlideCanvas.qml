pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Edit mode's center interactive WYSIWYG slide canvas (#178):
// - EditorCanvas's zoomable artboard, guides and status bar, at the audience's aspect ratio
// - 8-handle direct drag & resize with Photoshop-style magnetic horizontal/vertical center snapping
// - Double-click or Return starts inline WYSIWYG editing of the lyric, with Cmd+Return to split
//   the slide, or of this slide's own text for a box added to the template (#504)
FocusScope {
    id: canvas
    objectName: "editStagePreview"

    required property SlideSession session
    property real aspect: 16 / 9
    property var activeSlide: null
    property int activeSlideIndex: -1
    property bool objectSelected: false
    // Whether a resize keeps the box's aspect ratio (#400). The Box tab shares this setting.
    property bool aspectLocked: false
    property string problems: ""
    // Whether the open document is live (#578).
    property bool live: false
    property slideContent emptyContent

    readonly property bool editingText: _editingKey !== ""
    property string _editingKey: ""
    property string _editingRegion: ""   // "main", or a box that takes each slide's own text (#504)

    property alias zoomScale: board.zoomScale

    // A frame drag previews locally and commits on release (avoids rebuilding SlideStrip mid-drag).
    readonly property bool dragging: regionBox.dragging

    signal beforeMutate()
    signal objectPicked(string regionId)
    signal objectCleared()
    signal selectionCleared()
    signal focusCanvasRequested()

    readonly property var activeRegionContent: {
        if (!canvas.activeSlide || !canvas.activeSlide.content)
            return null
        const regs = canvas.activeSlide.content.regions
        return regs[canvas.session.regionId] ?? regs.main ?? null
    }

    readonly property rect activeFrame: regionBox.dragFrame
    // The style of the box that the canvas shows. It comes from the first selected slide, or from the
    // active slide if none is selected. It is null when there is neither.
    readonly property var shownStyle: {
        if (canvas.session.selectedKeys.length > 0) {
            const selected = canvas.session.slideStyle
            if (selected.frame)
                return selected
        }
        return canvas.activeRegionContent?.style ?? null
    }
    // The frame with no drag under way.
    readonly property rect restingFrame: {
        const f = canvas.shownStyle?.frame
        if (!f)
            return Qt.rect(canvas.session.safeAreaX, canvas.session.safeAreaY,
                           1 - 2 * canvas.session.safeAreaX, 1 - 2 * canvas.session.safeAreaY)
        // slideStyle has the template JSON's w and h. A regionStyle has a rect.
        return f.w !== undefined ? Qt.rect(f.x, f.y, f.w, f.h) : f
    }

    function startInlineEdit() {
        const region = canvas.session.regionId
        if (!canvas.activeSlide || (region !== "main" && !canvas.session.regionTakesSlideText) || !canvas.session.slidesEditable)
            return
        if (canvas.session.selectedKeys.length === 0) {
            canvas.beforeMutate()
            canvas.session.selectSlide(canvas.activeSlide.key, false)
        }
        canvas.objectPicked(region)
        canvas._editingKey = canvas.activeSlide.key
        canvas._editingRegion = region
        inlineEditor.text = region === "main" ? canvas.activeSlide.text : (canvas.activeRegionContent?.text ?? "")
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
        if (canvas._editingRegion === "main")
            canvas.session.setSlideText(key, nextText)
        else
            canvas.session.setSlideRegionText(key, canvas._editingRegion, nextText)
    }

    function splitInlineAtCursor() {
        if (canvas._editingKey === "" || canvas._editingRegion !== "main")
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
        canvas.session.nudgeSlideFrame(dxPx / board.refWidth, dyPx / board.refHeight, false)
    }

    // If the operator switches slides, clears object selection, or switches regions while editing,
    // commit outgoing inline text. A drag cancels itself on a switch (regionBox.dragKey), and here
    // when the object is deselected.
    onActiveSlideChanged: {
        if (canvas._editingKey !== "" && (!canvas.activeSlide || canvas.activeSlide.key !== canvas._editingKey))
            commitInlineEdit()
    }
    onObjectSelectedChanged: {
        if (!canvas.objectSelected && canvas.dragging)
            regionBox.cancelDrag()
        if (!canvas.objectSelected && canvas.editingText)
            commitInlineEdit()
    }
    Connections {
        target: canvas.session
        function onSelectionChanged() {
            if (canvas.editingText && canvas.session.regionId !== canvas._editingRegion)
                canvas.commitInlineEdit()
        }
    }

    // Canvas keyboard interactions (scoped to SlideCanvas focus so inspector inputs are untouched).
    Keys.onPressed: event => {
        if (canvas.editingText || !canvas.session.loaded)
            return
        if (canvas.dragging) {
            if (event.key === Qt.Key_Escape) {
                regionBox.cancelDrag()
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
    EditorCanvas {
        id: board
        anchors.fill: parent
        aspect: canvas.aspect
        problems: canvas.problems
        onScreenBar.live: canvas.live
        safeAreaX: canvas.session.safeAreaX
        safeAreaY: canvas.session.safeAreaY
        frame: canvas.activeFrame
        turn: canvas.shownStyle?.rotation ?? 0
        frameSelected: canvas.objectSelected && canvas.activeSlide !== null
        statusText: {
            const total = canvas.session.previewSlides.length
            if (total === 0 || !canvas.activeSlide)
                return "No slides"
            const group = canvas.activeSlide.groupLabel !== "" ? (" · " + canvas.activeSlide.groupLabel) : ""
            return "Slide " + (canvas.activeSlideIndex + 1) + " of " + total + group
        }
        panEnabled: !canvas.dragging && !canvas.editingText
        // Clicking empty artboard area outside the region box commits text, keeps/activates
        // the slide, and deselects the object box.
        onArtboardClicked: {
            canvas.commitInlineEdit()
            if (canvas.session.selectedKeys.length === 0 && canvas.session.activeSlideKey !== "") {
                canvas.beforeMutate()
                canvas.session.selectSlide(canvas.session.activeSlideKey, false)
            }
            canvas.objectCleared()
            canvas.focusCanvasRequested()
        }
        onSurroundClicked: {
            canvas.commitInlineEdit()
            canvas.selectionCleared()
            canvas.focusCanvasRequested()
        }

        screenItems: [
            // Live rendered slide through AudienceLyrics (hidden while inline editing main).
            // Moves translate smoothly on GPU; resizes preview via frameOverride with
            // zero SlideStrip thumbnail rebuilds until mouse release. A move of a turned box also uses
            // frameOverride (#401). The box can stick out past the slide, and AudienceLyrics clips at its
            // own edges, so moving all of it would also move the cut.
            AudienceLyrics {
                readonly property bool mainRegionDragging: canvas.dragging && canvas.session.regionId === "main"
                readonly property bool translated: mainRegionDragging && regionBox.dragIsMove && regionBox.turn === 0
                x: translated
                   ? (regionBox.dragFrame.x - regionBox.dragStart.x) * board.artboard.width : 0
                y: translated
                   ? (regionBox.dragFrame.y - regionBox.dragStart.y) * board.artboard.height : 0
                width: board.artboard.width
                height: board.artboard.height
                visible: !canvas.editingText
                content: canvas.activeSlide ? canvas.activeSlide.content : canvas.emptyContent
                frameOverride: mainRegionDragging && !translated
                    ? regionBox.dragFrame : Qt.rect(0, 0, 0, 0)
                outputAspect: canvas.aspect
                showsLive: false
            },

            // The box as the outputs draw it, behind the text being edited, which
            // AudienceLyrics stops drawing meanwhile. Here and not in regionBox, so the
            // box's shadow extends past its frame but stops at the slide's edge. It turns with the box.
            // It isn't mirrored, because the text isn't mirrored while it's edited (#401).
            Loader {
                x: regionBox.x
                y: regionBox.y
                width: regionBox.width
                height: regionBox.height
                rotation: regionBox.turn
                visible: canvas.editingText
                active: inlineContainer.styleObj !== null
                sourceComponent: BoxShape {
                    objectName: "inlineBoxShape"
                    boxStyle: inlineContainer.styleObj
                    outputHeight: board.artboard.height
                    dim: inlineContainer.styleObj?.opacity ?? 1
                }
            }
        ]

        // Interactive text region frame with 8 resize handles and inline WYSIWYG editor.
        RegionFrameOverlay {
            id: regionBox
            objectName: "canvasRegionBox"
            artboard: board.artboard
            visible: canvas.activeSlide !== null
            z: 10
            frame: canvas.restingFrame
            turn: canvas.shownStyle?.rotation ?? 0
            preview: canvas.session.previewDragFrame
            commit: canvas.session.dragSlideFrame
            // What a drag edits. A save landing mid-drag refreshes previewSlides and
            // signals selectionChanged with all three the same, and mustn't cancel it.
            dragKey: (canvas.activeSlide ? canvas.activeSlide.key : "") + "|" + canvas.session.regionId
                     + "|" + canvas.session.selectedKeys.join(",")
            snapEnabled: board.guidesVisible
            aspectLocked: canvas.aspectLocked
            handlesVisible: canvas.objectSelected && !canvas.editingText
            moveEnabled: !canvas.editingText && canvas.session.slidesEditable
            moveCursor: canvas.objectSelected ? Qt.SizeAllCursor : Qt.PointingHandCursor
            // Crisp when selected, a faint hover cue otherwise.
            fillColor: canvas.editingText ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.10) : "transparent"
            borderWidth: canvas.objectSelected || canvas.editingText ? 1.5 : 1
            borderColor: canvas.editingText || canvas.objectSelected ? Theme.accent
                       : (regionBox.hovered ? Theme.borderStrong : "transparent")

            onDragStarting: {
                canvas.commitInlineEdit()
                if (canvas.session.selectedKeys.length === 0 && canvas.activeSlide) {
                    canvas.beforeMutate()
                    canvas.session.selectSlide(canvas.activeSlide.key, false)
                }
                canvas.objectPicked(canvas.session.regionId)
                canvas.focusCanvasRequested()
            }
            onDoubleClicked: canvas.startInlineEdit()

            // Inline WYSIWYG text editor filling the box so clicks inside never fall through.
            Item {
                id: inlineContainer
                anchors.fill: parent
                visible: canvas.editingText
                clip: true

                readonly property var styleObj: canvas.activeRegionContent ? canvas.activeRegionContent.style : null
                readonly property int vAlign: styleObj ? styleObj.verticalAlignment : Text.AlignVCenter
                readonly property real scaledFontPx: Math.max(12, Math.round(board.artboard.height * (styleObj ? styleObj.maxSize : 0.085)))
                // Matches RegionBox's padPx.
                readonly property real boxPadPx: styleObj
                    ? Math.min(Math.round(board.artboard.height * styleObj.boxPadding),
                               Math.floor(Math.max(0, Math.min(width, height) - 2) / 2))
                    : 0
                readonly property bool isList: canvas.editingText && (styleObj?.isList ?? false)
                                               && !canvas.activeRegionContent.styled
                // The indent of the text as it's typed (#600). Empty text has the indent of its first marker, so
                // the caret doesn't move when that marker appears.
                readonly property int listIndent: isList
                    ? RegionFit.listIndent(inlineEditor.text.trim() !== "" ? inlineEditor.text : "1", styleObj, canvas.restingFrame,
                                           Qt.size(board.artboard.width, board.artboard.height), scaledFontPx) : 0
                readonly property var listMarkers: isList ? placedMarkers() : []

                // Returns the marker of each typed line, where the line is now.
                function placedMarkers(): var {
                    // positionToRectangle doesn't notify. These change when the lines move.
                    void [inlineEditor.width, inlineEditor.height, inlineEditor.contentWidth, inlineEditor.contentHeight,
                          inlineEditor.leftPadding, inlineEditor.horizontalAlignment, inlineEditor.verticalAlignment]
                    return RegionFit.typedMarkers(inlineEditor.text, styleObj, inlineEditor.font).map(marker => {
                        const word = inlineEditor.positionToRectangle(marker.at)
                        return {text: marker.text, x: word.x - marker.lead, baseline: word.y + typedMetrics.ascent}
                    })
                }

                FontMetrics {
                    id: typedMetrics
                    font: inlineEditor.font
                }

                // Beside the text and not in it, so the markers can't be selected or typed over.
                Loader {
                    x: inlineEditor.x
                    y: inlineEditor.y
                    active: inlineContainer.isList
                    sourceComponent: ListMarkers {
                        objectName: "inlineListMarkers"
                        opacity: inlineEditor.opacity
                        textStyle: inlineContainer.styleObj
                        fontFamily: inlineEditor.font.family
                        pixelSize: inlineContainer.scaledFontPx
                        outlined: false   // the TextEdit draws no outline
                        markers: inlineContainer.listMarkers
                    }
                }

                TextEdit {
                    id: inlineEditor
                    objectName: "inlineSlideEditor"
                    anchors.fill: parent
                    anchors.margins: inlineContainer.boxPadPx
                    leftPadding: inlineContainer.listIndent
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
