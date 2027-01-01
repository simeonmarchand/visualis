pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The canvas that both editors draw on (#554). Edit mode uses it in SlideCanvas, and Theme mode
// uses it in TemplateCanvas. It has the problem band, the zoomable artboard and the status bar with
// the box's position. The artboard has a checkerboard, a safe-area guide and a grid. Rulers run
// along the viewport's top and left (#406). The editor supplies the artboard's content and handles
// the keys.
Item {
    id: canvas

    property real aspect: 16 / 9
    property string problems: ""
    // A note under the problems, such as why nothing here can be changed.
    property string note: ""
    // Says whether the audience or the stage sees this (#578). The editor sets the bar's `live` or its text.
    readonly property alias onScreenBar: onScreenBar
    property real safeAreaX: 0
    property real safeAreaY: 0
    // The selected box that the status bar describes, as fractions of the artboard.
    property rect frame
    // The selected box's rotation, in degrees clockwise (#401). The rulers mark the upright frame.
    property real turn: 0
    property bool frameSelected: false
    // The status bar's text when no box is selected.
    property string statusText: ""
    // False while a drag or a text edit needs the mouse, so the zoomed canvas doesn't pan.
    property bool panEnabled: true

    // The right-click menu of the slide where there is no box. If this is null, the menu of the space around the slide
    // opens instead.
    property VMenu surfaceMenu: null

    // What the editor draws on the screen. It is under the guides and clipped to the screen's edge.
    property alias screenItems: screenSlot.data
    // What the editor draws over the screen. It isn't clipped, so handles at the edges stay whole.
    default property alias overlayItems: overlaySlot.data
    readonly property alias artboard: slideArtboard
    // The space around the artboard, in pixels. It is the same at any zoom.
    readonly property int margin: 28

    property bool checkerboardVisible: true
    property bool guidesVisible: true
    property bool gridVisible: false
    property bool rulersVisible: true
    // 0 means Fit; positive values are exact zoom multipliers against refWidth x refHeight.
    property real zoomScale: 0

    // The first is a click on the artboard that nothing in the slots takes. The second is a click on
    // the space around the artboard.
    signal artboardClicked()
    signal surroundClicked()

    readonly property int refWidth: Math.max(1, Math.round(1080 * canvas.aspect))
    readonly property int refHeight: 1080
    readonly property bool isHorizontallyCentered: Math.abs((frame.x + frame.width / 2) - 0.5) < 0.0002
    readonly property bool isVerticallyCentered: Math.abs((frame.y + frame.height / 2) - 0.5) < 0.0002

    readonly property real fitScale: {
        const availW = Math.max(120, stageViewport.width - canvas.margin * 2)
        const availH = Math.max(80, stageViewport.height - canvas.margin * 2)
        return Math.min(availW / canvas.refWidth, availH / canvas.refHeight)
    }
    readonly property real effectiveScale: zoomScale > 0 ? zoomScale : fitScale

    Rectangle {
        anchors.fill: parent
        color: Theme.bgSurfaceHover
    }

    readonly property list<real> zoomLevels: [0.5, 0.75, 1, 1.25]
    component ZoomItem: VMenuItem {
        required property real zoom   // 0 fits the slide in the viewport
        text: zoom === 0 ? "Fit" : Math.round(zoom * 100) + "%"
        inChoiceList: true
        chosen: canvas.zoomScale === zoom
        onTriggered: canvas.zoomScale = zoom
    }

    // The commands of the status bar's buttons, for a right-click around the slide (#571).
    VMenu {
        id: viewMenu
        objectName: "canvasViewMenu"
        ZoomItem { zoom: 0 }
        Repeater {
            model: canvas.zoomLevels
            delegate: ZoomItem {
                required property real modelData
                objectName: "viewZoom" + Math.round(zoom * 100)
                zoom: modelData
            }
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "viewRulers"
            text: "Rulers"
            inChoiceList: true
            chosen: canvas.rulersVisible
            onTriggered: canvas.rulersVisible = !canvas.rulersVisible
        }
        VMenuItem {
            objectName: "viewGuides"
            text: "Safe Area and Snap Guides"
            inChoiceList: true
            chosen: canvas.guidesVisible
            onTriggered: canvas.guidesVisible = !canvas.guidesVisible
        }
        VMenuItem {
            objectName: "viewGrid"
            text: "Grid Overlay"
            inChoiceList: true
            chosen: canvas.gridVisible
            onTriggered: canvas.gridVisible = !canvas.gridVisible
        }
        VMenuItem {
            objectName: "viewCheckerboard"
            text: "Transparency Grid"
            inChoiceList: true
            chosen: canvas.checkerboardVisible
            onTriggered: canvas.checkerboardVisible = !canvas.checkerboardVisible
        }
    }

    VMenu {
        id: zoomMenu
        objectName: "canvasZoomMenu"
        minimumWidth: 130
        ZoomItem { zoom: 0 }
        VMenuSeparator {}
        Repeater {
            model: canvas.zoomLevels
            delegate: ZoomItem {
                required property real modelData
                objectName: "canvasZoom" + Math.round(zoom * 100)
                zoom: modelData
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            visible: canvas.problems !== "" || canvas.note !== ""
            implicitHeight: band.implicitHeight + Theme.sm * 2
            color: Theme.bgWindow

            ColumnLayout {
                id: band
                anchors.fill: parent
                anchors.margins: Theme.sm
                spacing: Theme.xs

                Label {
                    objectName: "editorProblems"
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: canvas.problems
                    wrapMode: Text.WordWrap
                    color: Theme.warning
                }
                Label {
                    objectName: "canvasNote"
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: canvas.note
                    wrapMode: Text.WordWrap
                    color: Theme.textSecondary
                }
            }
        }

        // The rulers are beside the viewport, so they never cover the slide or take a press meant for it.
        // The first cell fills the corner where they meet.
        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            rowSpacing: 0
            columnSpacing: 0

            Rectangle {
                Layout.row: 0
                Layout.column: 0
                // This doesn't use fill, because fill would make this row and column share the
                // viewport's space.
                implicitWidth: leftRuler.implicitWidth
                implicitHeight: topRuler.implicitHeight
                visible: canvas.rulersVisible
                color: Theme.bgWindow
            }
            CanvasRuler {
                id: topRuler
                objectName: "canvasRulerTop"
                Layout.row: 0
                Layout.column: 1
                Layout.fillWidth: true
                visible: canvas.rulersVisible
                contentLength: stageViewport.contentWidth
                contentOffset: stageViewport.contentX
                slideStart: slideArtboard.x
                slideLength: slideArtboard.width
                refLength: canvas.refWidth
                markVisible: canvas.frameSelected
                markStart: canvas.frame.x
                markLength: canvas.frame.width
            }
            CanvasRuler {
                id: leftRuler
                objectName: "canvasRulerLeft"
                Layout.row: 1
                Layout.column: 0
                Layout.fillHeight: true
                visible: canvas.rulersVisible
                vertical: true
                contentLength: stageViewport.contentHeight
                contentOffset: stageViewport.contentY
                slideStart: slideArtboard.y
                slideLength: slideArtboard.height
                refLength: canvas.refHeight
                markVisible: canvas.frameSelected
                markStart: canvas.frame.y
                markLength: canvas.frame.height
            }

            Flickable {
                id: stageViewport
                objectName: "canvasViewport"
                Layout.row: 1
                Layout.column: 1
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentWidth: Math.max(width, slideArtboard.width + canvas.margin * 2)
                contentHeight: Math.max(height, slideArtboard.height + canvas.margin * 2)
                interactive: (contentWidth > width || contentHeight > height) && canvas.panEnabled
                ScrollBar.vertical: VScrollBar {}
                ScrollBar.horizontal: VScrollBar {}

                MenuTarget {
                    parent: stageViewport   // not the content, so the mark stays in view when the canvas is zoomed
                    anchors.fill: parent
                    z: -1
                    key: "canvas"
                    menuFor: () => viewMenu
                    markRadius: 0
                }

                // The bar is in the margin above the artboard. Its parent is the viewport, not the content, so
                // nothing moves when it shows or hides. If a zoomed slide is under the bar, scroll to the top to uncover it.
                OnScreenBar {
                    id: onScreenBar
                    objectName: "canvasOnScreenBar"
                    parent: stageViewport
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 2
                    z: 1
                }

                Item {
                    width: stageViewport.contentWidth
                    height: stageViewport.contentHeight

                    MouseArea {
                        anchors.fill: parent
                        onClicked: canvas.surroundClicked()
                    }

                    Rectangle {
                        id: slideArtboard
                        objectName: "editSlideArtboard"
                        anchors.centerIn: parent
                        width: Math.max(1, Math.round(canvas.refWidth * canvas.effectiveScale))
                        height: Math.max(1, Math.round(canvas.refHeight * canvas.effectiveScale))
                        color: Theme.canvasBlack
                        border.width: 1
                        border.color: Theme.borderDefault
                        // The clip is on canvasArtboardContent, so it never cuts off resize handles at the canvas edges.
                        clip: false

                        Item {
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

                            MouseArea {
                                anchors.fill: parent
                                onClicked: canvas.artboardClicked()
                            }

                            Item {
                                id: screenSlot
                                anchors.fill: parent
                            }

                            // Safe-area guide matching the template.
                            Rectangle {
                                objectName: "canvasSafeAreaGuide"
                                visible: canvas.guidesVisible
                                x: Math.round(parent.width * canvas.safeAreaX)
                                y: Math.round(parent.height * canvas.safeAreaY)
                                width: Math.round(parent.width * (1 - 2 * canvas.safeAreaX))
                                height: Math.round(parent.height * (1 - 2 * canvas.safeAreaY))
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

                        // This is over the slide, so the slide's picture doesn't cover the mark. It is under the boxes.
                        MenuTarget {
                            objectName: "canvasSurface"
                            anchors.fill: parent
                            key: "canvasSurface"
                            menuFor: () => canvas.surfaceMenu ?? viewMenu
                            markRadius: 0
                        }

                        Item {
                            id: overlaySlot
                            anchors.fill: parent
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

                // The selected box's geometry, or statusText when no box is selected.
                Label {
                    objectName: "canvasGeometryReadout"
                    Layout.fillWidth: true
                    text: {
                        if (!canvas.frameSelected)
                            return canvas.statusText
                        const f = canvas.frame
                        const px = Math.round(f.x * canvas.refWidth)
                        const py = Math.round(f.y * canvas.refHeight)
                        const pw = Math.round(f.width * canvas.refWidth)
                        const ph = Math.round(f.height * canvas.refHeight)
                        return "X: " + px + "   Y: " + py + "   W: " + pw + "   H: " + ph
                               + (canvas.turn !== 0 ? "   " + canvas.turn + "°" : "")
                    }
                    font: Theme.fontMonoCaption
                    color: Theme.textSecondary
                    elide: Text.ElideRight
                }

                // Centered indicator pill whenever the selected box is centered on H, V, or both.
                Rectangle {
                    objectName: "canvasCenteredBadge"
                    visible: canvas.frameSelected && (canvas.isHorizontallyCentered || canvas.isVerticallyCentered)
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

                VIconButton {
                    objectName: "canvasToggleRulers"
                    iconName: "ruler"
                    compact: true
                    focusPolicy: Qt.NoFocus
                    active: canvas.rulersVisible
                    tooltipText: "Rulers"
                    onClicked: canvas.rulersVisible = !canvas.rulersVisible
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
