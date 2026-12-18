pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Edit mode's center interactive WYSIWYG slide canvas (#178):
// - Zoomable 16:9 (or audience aspect) artboard over a dark surround + optional checkerboard
// - 8-handle direct drag & resize with Photoshop-style magnetic horizontal/vertical center snapping
// - Double-click (or Return) inline WYSIWYG text editing: the lyric, with Cmd+Return slide split,
//   or this slide's own text for a box added to the template (#504)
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
    // Whether a resize keeps the box's aspect ratio (#400). The Box tab shares this setting.
    property bool aspectLocked: false
    property string problems: ""
    property slideContent emptyContent

    readonly property bool editingText: _editingKey !== ""
    property string _editingKey: ""
    property string _editingRegion: ""   // "main", or a box that takes each slide's own text (#504)

    // Visual overlays & zoom state.
    property bool checkerboardVisible: true
    property bool guidesVisible: true
    property bool gridVisible: false
    // 0 means Fit; positive values are exact zoom multipliers against refWidth x refHeight.
    property real zoomScale: 0

    // A frame drag previews locally and commits on release (avoids rebuilding SlideStrip mid-drag).
    readonly property bool dragging: regionBox.dragging

    signal beforeMutate()
    signal objectPicked(string regionId)
    signal objectCleared()
    signal selectionCleared()
    signal focusCanvasRequested()

    readonly property int refWidth: Math.max(1, Math.round(1080 * canvas.aspect))
    readonly property int refHeight: 1080

    // Whether the selected region is a box a slide sets its own text for (#504).
    readonly property bool selectedRegionIsBox: {
        const regions = canvas.session.regions
        for (let i = 0; i < regions.length; ++i) {
            if (regions[i].id === canvas.session.regionId)
                return regions[i].fixedText === true
        }
        return false
    }

    readonly property var activeRegionContent: {
        if (!canvas.activeSlide || !canvas.activeSlide.content)
            return null
        const regs = canvas.activeSlide.content.regions
        return regs[canvas.session.regionId] ?? regs.main ?? null
    }

    readonly property rect activeFrame: regionBox.dragFrame
    // The frame with no drag under way.
    readonly property rect restingFrame: {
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
        const region = canvas.session.regionId
        if (!canvas.activeSlide || (region !== "main" && !canvas.selectedRegionIsBox) || !canvas.session.slidesEditable)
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
        canvas.session.nudgeSlideFrame(dxPx / canvas.refWidth, dyPx / canvas.refHeight, false)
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

    VMenu {
        id: zoomMenu
        objectName: "canvasZoomMenu"
        minimumWidth: 130
        VMenuItem { text: "Fit"; onTriggered: canvas.zoomScale = 0 }
        VMenuSeparator {}
        VMenuItem { objectName: "canvasZoom50"; text: "50%"; onTriggered: canvas.zoomScale = 0.5 }
        VMenuItem { text: "75%"; onTriggered: canvas.zoomScale = 0.75 }
        VMenuItem { text: "100%"; onTriggered: canvas.zoomScale = 1.0 }
        VMenuItem { text: "125%"; onTriggered: canvas.zoomScale = 1.25 }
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
                color: Theme.warning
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
                        objectName: "canvasArtboardContent"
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
                            x: mainRegionDragging && regionBox.dragIsMove
                               ? (regionBox.dragFrame.x - regionBox.dragStart.x) * artboardContent.width : 0
                            y: mainRegionDragging && regionBox.dragIsMove
                               ? (regionBox.dragFrame.y - regionBox.dragStart.y) * artboardContent.height : 0
                            width: artboardContent.width
                            height: artboardContent.height
                            visible: !canvas.editingText
                            content: canvas.activeSlide ? canvas.activeSlide.content : canvas.emptyContent
                            frameOverride: mainRegionDragging && !regionBox.dragIsMove
                                ? regionBox.dragFrame : Qt.rect(0, 0, 0, 0)
                            showsLive: false
                        }

                        // The box as the outputs draw it, behind the text being edited, which
                        // AudienceLyrics stops drawing meanwhile. Here and not in regionBox, so the
                        // box's shadow falls past its frame but stops at the slide's edge.
                        Loader {
                            x: regionBox.x
                            y: regionBox.y
                            width: regionBox.width
                            height: regionBox.height
                            visible: canvas.editingText
                            active: inlineContainer.styleObj !== null
                            sourceComponent: BoxShape {
                                objectName: "inlineBoxShape"
                                boxStyle: inlineContainer.styleObj
                                outputHeight: slideArtboard.height
                                dim: inlineContainer.styleObj?.opacity ?? 1
                            }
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
                    }

                    // Interactive text region frame with 8 resize handles and inline WYSIWYG editor.
                    RegionFrameOverlay {
                        id: regionBox
                        objectName: "canvasRegionBox"
                        artboard: slideArtboard
                        visible: canvas.activeSlide !== null
                        z: 10
                        frame: canvas.restingFrame
                        preview: canvas.session.previewDragFrame
                        commit: canvas.session.dragSlideFrame
                        // What a drag edits. A save landing mid-drag refreshes previewSlides and
                        // signals selectionChanged with all three the same, and mustn't cancel it.
                        dragKey: (canvas.activeSlide ? canvas.activeSlide.key : "") + "|" + canvas.session.regionId
                                 + "|" + canvas.session.selectedKeys.join(",")
                        snapEnabled: canvas.guidesVisible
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
                            readonly property real scaledFontPx: Math.max(12, Math.round(slideArtboard.height * (styleObj ? styleObj.maxSize : 0.085)))
                            // Matches RegionBox's padPx.
                            readonly property real boxPadPx: styleObj
                                ? Math.min(Math.round(slideArtboard.height * styleObj.boxPadding),
                                           Math.floor(Math.max(0, Math.min(width, height) - 2) / 2))
                                : 0

                            TextEdit {
                                id: inlineEditor
                                objectName: "inlineSlideEditor"
                                anchors.fill: parent
                                anchors.margins: inlineContainer.boxPadPx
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
