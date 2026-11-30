pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Operator window: toolbar, safety banners, and 3-pane studio layout (Library + Service on
// the left, SlideGrid in the center, Live Preview + Layer Clear + OutputSettings on the right).
// Keys from #24.
Window {
    id: root
    objectName: "operatorWindow"
    title: "Visualis"
    width: 1280
    height: 800
    minimumWidth: 900
    minimumHeight: 600
    visible: true
    color: Theme.bgWindow

    onClosing: Qt.quit()   // visible output windows would otherwise keep the app running

    property int libraryTab: 0        // 0 = Songs, 1 = Media
    property int previewMode: 0       // 0 = Audience, 1 = Stage
    property bool rightRailVisible: true

    readonly property bool textLive: LiveState.hasSlide && !LiveState.textCleared
    readonly property bool backgroundLive: LiveState.backgroundId !== "" && !LiveState.backgroundCleared
    readonly property bool anyLive: textLive || backgroundLive

    readonly property bool audienceAssigned: (OutputController.assignments["audience"] ?? "") !== ""
    readonly property bool stageAssigned: (OutputController.assignments["stage"] ?? "") !== ""
    readonly property int connectedOutputs: (audienceAssigned ? 1 : 0) + (stageAssigned ? 1 : 0)

    readonly property string centerTitle: slideGrid.title !== "" ? slideGrid.title
        : (ServiceList.openTitle !== "" ? ServiceList.openTitle : "Visualis")
    readonly property string centerSubtitle: {
        const parts = []
        if (slideGrid.showsItem && ServiceList.openTitle !== "")
            parts.push(ServiceList.openTitle)
        else if (slideGrid.title !== "")
            parts.push("Library")
        const count = slideGrid.slides ? slideGrid.slides.length : 0
        if (count > 0)
            parts.push(count === 1 ? "1 slide" : count + " slides")
        return parts.join("  \u00b7  ")
    }

    // Keys (#24). Application-wide, so they work whichever window has focus; buttons, lists,
    // and the grid don't take focus, so Space never presses a button instead (P1 keyboard
    // test, row 8). While typing in a text field the keys type instead, and while a dialog
    // is open even Esc belongs to the dialog.
    readonly property bool editingText: activeFocusItem instanceof TextInput || activeFocusItem instanceof TextEdit
    // The song and template editors are their own windows: while one is in front, keys edit
    // in it. `visible` too, because `active` isn't always cleared when the window closes.
    readonly property bool editorInFront: (songEditor.visible && songEditor.active)
                                          || (templateEditor.visible && templateEditor.active)
    readonly property bool dialogOpen: songList.dialogOpen || mediaPane.dialogOpen
                                       || servicePane.dialogOpen || outputSettings.dialogOpen
    readonly property bool keysEnabled: !editingText && !dialogOpen && !editorInFront

    component LibraryTabButton: AbstractButton {
        id: tabBtn
        property string iconName: ""
        property bool activeTab: false

        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        implicitHeight: 26
        implicitWidth: tabContent.implicitWidth + Theme.md
        padding: 0

        contentItem: RowLayout {
            id: tabContent
            anchors.centerIn: parent
            spacing: Theme.xs + 1

            VIcon {
                visible: tabBtn.iconName !== ""
                name: tabBtn.iconName
                size: 13
                color: tabBtn.activeTab ? Theme.textPrimary : (tabBtn.hovered ? Theme.textSecondary : Theme.textTertiary)
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                text: tabBtn.text
                font: Theme.fontBodyMedium
                color: tabBtn.activeTab || tabBtn.hovered ? Theme.textPrimary : Theme.textSecondary
                Layout.alignment: Qt.AlignVCenter
            }
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: tabBtn.activeTab ? Theme.bgSurfaceHover
                 : (tabBtn.down ? Theme.bgSurfacePressed
                 : (tabBtn.hovered ? Theme.bgSurface : "transparent"))
            border.width: tabBtn.activeTab ? 1 : 0
            border.color: tabBtn.activeTab ? Theme.borderDefault : "transparent"

            Behavior on color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }
        }
    }

    component LayerClearPill: AbstractButton {
        id: pill
        property string labelText: ""
        property string shortcutHint: ""
        property bool layerActive: false

        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        implicitHeight: 32
        leftPadding: Theme.sm
        rightPadding: Theme.sm
        topPadding: 0
        bottomPadding: 0
        Layout.fillWidth: true

        readonly property color fillColor: {
            if (layerActive) {
                if (down)
                    return Theme.livePressed
                return hovered ? Qt.rgba(Theme.live.r, Theme.live.g, Theme.live.b, 0.28) : Theme.liveMuted
            }
            if (down)
                return Theme.bgSurfacePressed
            return hovered ? Theme.bgSurfaceHover : Theme.bgSurface
        }

        contentItem: RowLayout {
            spacing: Theme.xs + 1

            Rectangle {
                Layout.preferredWidth: 6
                Layout.preferredHeight: 6
                radius: Theme.radiusPill
                color: pill.layerActive ? Theme.live : Theme.textTertiary
                opacity: pill.layerActive ? 1.0 : 0.45
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                Layout.fillWidth: true
                text: pill.labelText
                font.pixelSize: Theme.fontSizeCaption
                font.weight: pill.layerActive ? Font.DemiBold : Font.Medium
                color: pill.layerActive ? Theme.textPrimary : (pill.hovered ? Theme.textSecondary : Theme.textTertiary)
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }

            Text {
                visible: pill.shortcutHint !== ""
                text: pill.shortcutHint
                font: Theme.fontMonoCaption
                color: pill.layerActive ? Theme.textSecondary : Theme.textTertiary
                verticalAlignment: Text.AlignVCenter
            }
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: pill.fillColor
            border.width: 1
            border.color: pill.layerActive ? Theme.live : (pill.hovered ? Theme.borderStrong : Theme.borderSubtle)

            Behavior on color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }
            Behavior on border.color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }
        }
    }

    Shortcut {
        sequences: ["Right", "Down", "Space", "PgDown"]   // clickers send Page Down / Page Up
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled
        onActivated: Commands.run("next_slide")
    }
    Shortcut {
        sequences: ["Left", "Up", "PgUp"]
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled
        onActivated: Commands.run("prev_slide")
    }
    Shortcut {
        sequence: "C"
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled
        onActivated: Commands.run("clear_text")
    }
    Shortcut {
        sequence: "B"
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled
        onActivated: Commands.run("clear_background")
    }
    Shortcut {
        sequence: "Esc"   // the panic key: works even while typing in search
        context: Qt.ApplicationShortcut
        enabled: !root.dialogOpen && !root.editorInFront
        onActivated: Commands.run("clear_all")
    }
    // The service (#51): Return takes the selected item live; Option+Up/Down moves it.
    Shortcut {
        sequences: ["Return", "Enter"]
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled && ServiceList.inGrid
        onActivated: Commands.run("goto_item", ServiceList.selectedIndex)
    }
    Shortcut {
        sequence: "Alt+Up"
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled && ServiceList.selectedIndex > 0
        onActivated: ServiceList.moveItem(ServiceList.selectedIndex, ServiceList.selectedIndex - 1)
    }
    Shortcut {
        sequence: "Alt+Down"
        context: Qt.ApplicationShortcut
        enabled: root.keysEnabled && ServiceList.selectedIndex >= 0
        onActivated: ServiceList.moveItem(ServiceList.selectedIndex, ServiceList.selectedIndex + 1)
    }
    // Shift + a group's first letter: Shift+C the next Chorus, Shift+V the next Verse...
    Instantiator {
        model: 26
        delegate: Shortcut {
            required property int index
            readonly property string letter: String.fromCharCode(65 + index)
            sequence: "Shift+" + letter
            context: Qt.ApplicationShortcut
            enabled: root.keysEnabled
            onActivated: Commands.run("goto_group", letter)
        }
    }

    OutputWindow { id: audienceOutput; role: "audience" }
    OutputWindow { id: stageOutput; role: "stage" }
    SongEditorWindow { id: songEditor }
    TemplateEditorWindow {
        id: templateEditor
        // The audience's shape once it's on a display; until then the usual 16:9.
        aspect: audienceOutput.visible && audienceOutput.height > 0 ? audienceOutput.width / audienceOutput.height : 16 / 9
    }

    Component.onCompleted: {
        OutputController.setOperatorWindow(root)
        OutputController.addOutput("audience", audienceOutput)
        OutputController.addOutput("stage", stageOutput)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Top Application Toolbar (spec §6.1)
        Rectangle {
            id: toolbar
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            color: Theme.bgWindow

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.md
                spacing: Theme.sm

                // Left zone: subtle branding + quick actions
                RowLayout {
                    spacing: Theme.sm

                    VIcon {
                        name: "layers"
                        size: 16
                        color: Theme.accent
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Text {
                        text: "Visualis"
                        font: Theme.fontBodyMedium
                        color: Theme.textPrimary
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 16
                        color: Theme.borderSubtle
                        Layout.alignment: Qt.AlignVCenter
                    }

                    VButton {
                        objectName: "toolbarTemplatesButton"
                        text: "Templates…"
                        iconName: "palette"
                        variant: "ghost"
                        compact: true
                        focusPolicy: Qt.NoFocus
                        onClicked: templateEditor.open()
                    }
                }

                // Center zone: active song/service title and subtitle
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    Text {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: root.centerTitle
                        font: Theme.fontBodyMedium
                        color: Theme.textPrimary
                        elide: Text.ElideRight
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: text !== ""
                        horizontalAlignment: Text.AlignHCenter
                        text: root.centerSubtitle
                        font: Theme.fontCaption
                        color: Theme.textSecondary
                        elide: Text.ElideRight
                    }
                }

                // Right zone: output status pill, quick clear all, right rail toggle
                RowLayout {
                    spacing: Theme.xs + 2

                    AbstractButton {
                        id: outputStatusPill
                        objectName: "outputStatusPill"
                        focusPolicy: Qt.NoFocus
                        hoverEnabled: true
                        implicitWidth: statusBadge.implicitWidth
                        implicitHeight: 26
                        padding: 0
                        onClicked: {
                            root.rightRailVisible = true
                            rightRailScroll.contentY = 0
                        }

                        contentItem: VBadge {
                            id: statusBadge
                            anchors.verticalCenter: parent.verticalCenter
                            tone: root.connectedOutputs > 0 ? "success" : "neutral"
                            showDot: true
                            text: root.connectedOutputs === 2 ? "2 Outputs On"
                                : (root.connectedOutputs === 1 ? (root.audienceAssigned ? "Audience On" : "Stage On")
                                : "Outputs Off")
                        }

                        background: Rectangle {
                            radius: Theme.radiusPill
                            color: outputStatusPill.down ? Theme.bgSurfacePressed
                                 : (outputStatusPill.hovered ? Theme.bgSurfaceHover : "transparent")
                        }

                        VTooltip {
                            visible: outputStatusPill.hovered
                            text: root.connectedOutputs > 0
                                ? "External outputs active — click to view display settings"
                                : "No external outputs assigned — click to configure displays"
                        }
                    }

                    VIconButton {
                        objectName: "toolbarClearAll"
                        iconName: "clear-all"
                        danger: true
                        active: root.anyLive
                        compact: true
                        focusPolicy: Qt.NoFocus
                        tooltipText: "Clear All"
                        shortcutText: "Esc"
                        onClicked: Commands.run("clear_all")
                    }

                    VIconButton {
                        objectName: "toggleRightRail"
                        iconName: "sidebar-right"
                        active: root.rightRailVisible
                        compact: true
                        focusPolicy: Qt.NoFocus
                        tooltipText: root.rightRailVisible ? "Hide Preview & Outputs" : "Show Preview & Outputs"
                        onClicked: root.rightRailVisible = !root.rightRailVisible
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.borderSubtle
            }
        }

        // Live Safety & Status Banners Strip (collapses when none active)
        Rectangle {
            id: bannersStrip
            readonly property bool anyBanner: Recovery.message !== ""
                                              || liveRefusal.reason !== ""
                                              || LiveState.heldBack !== ""
                                              || SongLibrary.error !== ""
            Layout.fillWidth: true
            visible: anyBanner
            implicitHeight: bannersCol.implicitHeight + Theme.sm * 2
            color: Theme.bgWindow

            ColumnLayout {
                id: bannersCol
                anchors.fill: parent
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.md
                anchors.topMargin: Theme.sm
                anchors.bottomMargin: Theme.sm
                spacing: Theme.xs + 2

                Rectangle {
                    objectName: "recoveryMessage"
                    Layout.fillWidth: true
                    visible: Recovery.message !== ""
                    implicitHeight: recoveryRow.implicitHeight + Theme.sm
                    radius: Theme.radiusSm
                    color: Theme.cuedMuted
                    border.width: 1
                    border.color: Qt.rgba(Theme.cued.r, Theme.cued.g, Theme.cued.b, 0.4)

                    RowLayout {
                        id: recoveryRow
                        anchors.fill: parent
                        anchors.leftMargin: Theme.sm + 2
                        anchors.rightMargin: Theme.sm
                        anchors.topMargin: Theme.xs
                        anchors.bottomMargin: Theme.xs
                        spacing: Theme.sm

                        VIcon {
                            name: "alert-triangle"
                            size: 14
                            color: Theme.cued
                            Layout.alignment: Qt.AlignVCenter
                        }
                        Label {
                            Layout.fillWidth: true
                            text: Recovery.message
                            wrapMode: Text.WordWrap
                            font: Theme.fontBody
                            color: Theme.textPrimary
                        }
                        VButton {
                            text: "OK"
                            variant: "secondary"
                            compact: true
                            focusPolicy: Qt.NoFocus
                            onClicked: Recovery.dismiss()
                        }
                    }
                }

                // A song too big to take live (#83): what was live stays, and this says why.
                Rectangle {
                    id: liveRefusal
                    property string reason: ""
                    objectName: "liveRefusal"
                    Layout.fillWidth: true
                    visible: reason !== ""
                    implicitHeight: refusalRow.implicitHeight + Theme.sm
                    radius: Theme.radiusSm
                    color: Theme.cuedMuted
                    border.width: 1
                    border.color: Qt.rgba(Theme.cued.r, Theme.cued.g, Theme.cued.b, 0.4)

                    Connections {
                        target: LiveState
                        function onRefused(reason: string) { liveRefusal.reason = reason }
                    }

                    RowLayout {
                        id: refusalRow
                        anchors.fill: parent
                        anchors.leftMargin: Theme.sm + 2
                        anchors.rightMargin: Theme.sm
                        anchors.topMargin: Theme.xs
                        anchors.bottomMargin: Theme.xs
                        spacing: Theme.sm

                        VIcon {
                            name: "alert-circle"
                            size: 14
                            color: Theme.cued
                            Layout.alignment: Qt.AlignVCenter
                        }
                        Label {
                            Layout.fillWidth: true
                            text: liveRefusal.reason
                            wrapMode: Text.WordWrap
                            font: Theme.fontBody
                            color: Theme.textPrimary
                        }
                        VButton {
                            text: "OK"
                            variant: "secondary"
                            compact: true
                            focusPolicy: Qt.NoFocus
                            onClicked: liveRefusal.reason = ""
                        }
                    }
                }

                // The live song changed so it can't show (deleted, or over the limits): the audience
                // keeps the copy it has until another item goes live (#93).
                Rectangle {
                    objectName: "liveHeldBack"
                    readonly property string text: LiveState.heldBack
                    Layout.fillWidth: true
                    visible: LiveState.heldBack !== ""
                    implicitHeight: heldBackRow.implicitHeight + Theme.sm
                    radius: Theme.radiusSm
                    color: Theme.cuedMuted
                    border.width: 1
                    border.color: Qt.rgba(Theme.cued.r, Theme.cued.g, Theme.cued.b, 0.4)

                    RowLayout {
                        id: heldBackRow
                        anchors.fill: parent
                        anchors.leftMargin: Theme.sm + 2
                        anchors.rightMargin: Theme.sm + 2
                        anchors.topMargin: Theme.xs
                        anchors.bottomMargin: Theme.xs
                        spacing: Theme.sm

                        VIcon {
                            name: "alert-triangle"
                            size: 14
                            color: Theme.cued
                            Layout.alignment: Qt.AlignVCenter
                        }
                        Label {
                            Layout.fillWidth: true
                            text: LiveState.heldBack
                            wrapMode: Text.WordWrap
                            font: Theme.fontBody
                            color: Theme.textPrimary
                        }
                    }
                }

                Rectangle {
                    objectName: "libraryError"
                    readonly property string text: "The song library couldn't be opened: " + SongLibrary.error
                    Layout.fillWidth: true
                    visible: SongLibrary.error !== ""
                    implicitHeight: libraryErrorRow.implicitHeight + Theme.sm
                    radius: Theme.radiusSm
                    color: Theme.liveMuted
                    border.width: 1
                    border.color: Qt.rgba(Theme.live.r, Theme.live.g, Theme.live.b, 0.45)

                    RowLayout {
                        id: libraryErrorRow
                        anchors.fill: parent
                        anchors.leftMargin: Theme.sm + 2
                        anchors.rightMargin: Theme.sm + 2
                        anchors.topMargin: Theme.xs
                        anchors.bottomMargin: Theme.xs
                        spacing: Theme.sm

                        VIcon {
                            name: "alert-circle"
                            size: 14
                            color: Theme.live
                            Layout.alignment: Qt.AlignVCenter
                        }
                        Label {
                            Layout.fillWidth: true
                            text: "The song library couldn't be opened: " + SongLibrary.error
                            wrapMode: Text.WordWrap
                            font: Theme.fontBody
                            color: Theme.textPrimary
                        }
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.borderSubtle
            }
        }

        // 3-Pane Studio SplitView
        SplitView {
            id: mainSplit
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Horizontal

            handle: VSplitHandle {
                splitOrientation: Qt.Horizontal
            }

            // Left Rail: vertical SplitView of Library (Songs | Media) + Service
            SplitView {
                id: leftRail
                orientation: Qt.Vertical
                SplitView.preferredWidth: 270
                SplitView.minimumWidth: 220
                SplitView.maximumWidth: 420

                handle: VSplitHandle {
                    splitOrientation: Qt.Vertical
                }

                // Top Pane — Library (Songs | Media)
                Rectangle {
                    color: Theme.bgPanel
                    SplitView.preferredHeight: 280
                    SplitView.minimumHeight: 180

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        // Library header with Songs | Media tab strip
                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 34
                            color: Theme.bgPanel

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: Theme.sm
                                anchors.rightMargin: Theme.sm
                                spacing: Theme.xs

                                LibraryTabButton {
                                    objectName: "songsTab"
                                    text: "Songs"
                                    iconName: "music"
                                    activeTab: root.libraryTab === 0
                                    onClicked: root.libraryTab = 0
                                }

                                LibraryTabButton {
                                    objectName: "mediaTab"
                                    text: "Media"
                                    iconName: "image"
                                    activeTab: root.libraryTab === 1
                                    onClicked: root.libraryTab = 1
                                }

                                Item { Layout.fillWidth: true }
                            }

                            Rectangle {
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                height: 1
                                color: Theme.borderSubtle
                            }
                        }

                        StackLayout {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            currentIndex: root.libraryTab

                            SongListPane {
                                id: songList
                            }
                            MediaPane {
                                id: mediaPane
                            }
                        }
                    }
                }

                // Bottom Pane — Service
                Rectangle {
                    color: Theme.bgPanel
                    SplitView.fillHeight: true
                    SplitView.minimumHeight: 220

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        VSectionHeader {
                            Layout.fillWidth: true
                            title: "Service"
                            iconName: "list"
                        }

                        ServicePane {
                            id: servicePane
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                        }
                    }
                }
            }

            // Center Stage: SlideGrid
            Rectangle {
                color: Theme.bgPanel
                SplitView.fillWidth: true
                SplitView.minimumWidth: 360

                SlideGrid {
                    id: slideGrid
                    readonly property bool showsItem: ServiceList.inGrid
                    anchors.fill: parent
                    anchors.margins: Theme.md
                    title: showsItem ? ServiceList.selectedTitle : SongLibrary.selectedTitle
                    slides: showsItem ? ServiceList.selectedSlides : SongLibrary.selectedSlides
                    songId: showsItem ? ServiceList.selectedSongId : SongLibrary.selectedId
                    // A song live from a service item may use another arrangement than the
                    // library's, so it's only the live one here when it's the same item.
                    showingLive: showsItem ? LiveState.itemId !== "" && LiveState.itemIndex === ServiceList.selectedIndex
                                           : LiveState.songId !== "" && LiveState.itemId === ""
                                             && LiveState.songId === SongLibrary.selectedId
                    onTileClicked: index => {
                        if (showingLive)
                            Commands.run("goto_slide", index)
                        else if (showsItem)
                            Commands.run("goto_item", [ServiceList.selectedIndex, index])
                        else
                            SongLibrary.goLive(index)   // a library song isn't a service item: no command names it
                    }
                    onEditRequested: songId => songEditor.edit(songId)
                }
            }

            // Right Rail: Live Preview + Layer Clear Controls + Scrollable OutputSettings
            Rectangle {
                id: rightRail
                objectName: "rightRail"
                visible: root.rightRailVisible
                color: Theme.bgPanel
                SplitView.preferredWidth: 300
                SplitView.minimumWidth: 250
                SplitView.maximumWidth: 420

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    // Top — Live Output Preview Header
                    VSectionHeader {
                        Layout.fillWidth: true
                        title: "Preview"
                        iconName: "monitor"

                        VSegmentedControl {
                            objectName: "previewModeToggle"
                            compact: true
                            model: ["Audience", "Stage"]
                            currentIndex: root.previewMode
                            segmentFocusPolicy: Qt.NoFocus
                            onActivated: index => root.previewMode = index
                        }
                    }

                    // 16:9 Live Preview Canvas + Layer Clear Controls
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.margins: Theme.md
                        spacing: Theme.sm

                        Rectangle {
                            id: previewFrame
                            objectName: "livePreviewFrame"
                            Layout.fillWidth: true
                            Layout.preferredHeight: width > 0 ? Math.round(width * 9 / 16) : 150
                            color: Theme.canvasBlack
                            radius: Theme.radiusMd
                            border.width: 1
                            border.color: root.anyLive ? Theme.live : Theme.borderDefault
                            clip: true

                            Behavior on border.color {
                                ColorAnimation {
                                    duration: Theme.durationFast
                                    easing.type: Theme.easingType
                                }
                            }

                            VBadge {
                                objectName: "livePreviewBadge"
                                visible: root.anyLive
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.margins: Theme.sm
                                z: 2
                                text: "LIVE"
                                tone: "live"
                                showDot: true
                            }

                            Item {
                                id: audiencePreview
                                objectName: "audiencePreview"
                                anchors.fill: parent
                                visible: root.previewMode === 0

                                BackgroundView {
                                    anchors.fill: parent
                                }

                                AudienceLyrics {
                                    anchors.fill: parent
                                    showsLive: true
                                }

                                // Restrained empty state when nothing is on-air.
                                Item {
                                    objectName: "outputClearOverlay"
                                    anchors.fill: parent
                                    visible: !root.anyLive

                                    ColumnLayout {
                                        anchors.centerIn: parent
                                        spacing: Theme.xs

                                        VIcon {
                                            Layout.alignment: Qt.AlignHCenter
                                            name: "monitor"
                                            size: 22
                                            color: Theme.textTertiary
                                        }

                                        Text {
                                            Layout.alignment: Qt.AlignHCenter
                                            text: "Output Clear"
                                            font: Theme.fontCaption
                                            color: Theme.textTertiary
                                        }
                                    }
                                }
                            }

                            Loader {
                                id: stagePreviewLoader
                                objectName: "stagePreviewLoader"
                                anchors.fill: parent
                                active: root.previewMode === 1 && previewFrame.height >= 20
                                visible: root.previewMode === 1
                                sourceComponent: StageDisplay {}
                            }
                        }

                        // ProPresenter-inspired Layer Clear Controls
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: Theme.xs + 2

                            LayerClearPill {
                                objectName: "clearAllButton"
                                labelText: "Clear All"
                                shortcutHint: "Esc"
                                layerActive: root.anyLive
                                onClicked: Commands.run("clear_all")
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.xs + 2

                                LayerClearPill {
                                    objectName: "clearTextButton"
                                    labelText: "Clear Text"
                                    shortcutHint: "C"
                                    layerActive: root.textLive
                                    onClicked: Commands.run("clear_text")
                                }

                                LayerClearPill {
                                    objectName: "clearBackgroundButton"
                                    labelText: LiveState.backgroundCleared ? "Show Bg" : "Clear Bg"
                                    shortcutHint: "B"
                                    layerActive: root.backgroundLive
                                    onClicked: Commands.run(LiveState.backgroundCleared ? "show_background" : "clear_background")
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 1
                        color: Theme.borderSubtle
                    }

                    // Bottom — Scrollable Output & Settings Panel (eagerly instantiated)
                    Flickable {
                        id: rightRailScroll
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        contentWidth: width
                        contentHeight: outputSettings.implicitHeight + Theme.md * 2
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: VScrollBar {}

                        OutputSettings {
                            id: outputSettings
                            x: Theme.md
                            y: Theme.md
                            width: Math.max(0, rightRailScroll.width - Theme.md * 2)
                            onTemplatesRequested: templateEditor.open()
                        }
                    }
                }
            }
        }
    }
}
