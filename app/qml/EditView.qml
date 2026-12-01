pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// Edit mode (#158, #177): full-width 3-pane slide editor workspace.
// Left: grouped 16:9 slide strip + pinned Objects panel.
// Center: active slide 16:9 stage preview + status bar.
// Right: Song properties (when no slide is selected) or selected slides' style inspector,
// plus a pinned bottom-right Show button.
SongSessionView {
    id: view
    objectName: "editView"
    padding: 0
    emptyPrompt: "No song selected — return to Show or press ⌘F to search"

    property real aspect: 16 / 9
    property bool objectSelected: false
    property string _trackedSongId: session.songId
    property slideContent emptyContent

    signal showRequested()

    readonly property bool dialogOpen: confirmDelete.visible || colorDialog.visible || backgroundPicker.visible

    readonly property int activeSlideIndex: {
        const slides = view.session.previewSlides
        if (slides.length === 0)
            return -1
        const key = view.session.activeSlideKey
        if (key !== "") {
            for (let i = 0; i < slides.length; ++i) {
                if (slides[i].key === key)
                    return i
            }
        }
        return 0
    }

    readonly property var activeSlide: activeSlideIndex >= 0 ? view.session.previewSlides[activeSlideIndex] : null

    function commitPending() {
        applyPendingFields()
        view.session.flush()
    }

    // A title, credit, group label or arrangement name still being typed. All read first: each
    // save resets the fields to what the song has, and a rename rebuilds the lists.
    function applyPendingFields() {
        const t = titleField.text, c = ccli.text, a = authors.text, r = copyright.text
        const groups = []
        for (let i = 0; i < groupList.count; ++i) {
            const row = groupList.itemAtIndex(i) as GroupRow
            if (row && row.labelField.text !== row.modelData.label)
                groups.push({ id: row.modelData.id, label: row.labelField.text })
        }
        const arrangement = arrangementName.visible && arrangementName.text !== arrangementName.saved
            ? { id: view.session.arrangementId, name: arrangementName.text } : null
        for (const g of groups)
            view.session.renameGroup(g.id, g.label)
        if (arrangement)
            view.session.renameArrangement(arrangement.id, arrangement.name)
        view.session.setTitle(t)
        view.session.setCredits(c, a, r)
    }

    function applyCredits() {
        view.session.setCredits(ccli.text, authors.text, copyright.text)
    }

    Connections {
        target: view.session
        function onLeavingSong() { view.applyPendingFields() }
        function onChanged() {
            if (view.session.songId !== view._trackedSongId) {
                view._trackedSongId = view.session.songId
                view.objectSelected = false
            }
        }
        function onSelectionChanged() {
            if (view.session.selectedKeys.length === 0)
                view.objectSelected = false
        }
    }

    BackgroundPicker {
        id: backgroundPicker
        objectName: "songBackgroundPicker"
    }

    ColorDialog {
        id: colorDialog
        property string groupId
        onAccepted: view.session.setGroupColor(groupId, selectedColor.toString())
    }

    // Styled like MediaDeleteDialog.
    Dialog {
        id: confirmDelete
        objectName: "confirmDelete"
        title: "Delete \"" + view.session.title + "\"?"
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: parent ? Math.min(440, parent.width - 48) : 440
        padding: 20
        onAccepted: view.session.deleteSong()

        Overlay.modal: Rectangle { color: Theme.scrim }
        background: Rectangle {
            radius: Theme.radiusLg
            color: Theme.bgElevated
            border.width: 1
            border.color: Theme.borderDefault
        }
        header: RowLayout {
            spacing: Theme.sm + 2
            VIcon {
                Layout.leftMargin: 20
                Layout.topMargin: Theme.lg
                name: "trash"
                size: 18
                color: Theme.live
            }
            Label {
                Layout.fillWidth: true
                Layout.rightMargin: 20
                Layout.topMargin: Theme.lg
                text: confirmDelete.title
                font: Theme.fontTitle
                color: Theme.textPrimary
                elide: Text.ElideMiddle
            }
        }
        contentItem: Label {
            text: "The song and its arrangements are removed from the library. What's on screen now stays."
            wrapMode: Text.WordWrap
            font: Theme.fontBody
            color: Theme.textSecondary
        }
        footer: RowLayout {
            spacing: Theme.sm
            VButton {
                Layout.leftMargin: 20
                Layout.bottomMargin: Theme.lg
                text: "Cancel"
                onClicked: confirmDelete.reject()
            }
            Item { Layout.fillWidth: true }
            VButton {
                Layout.rightMargin: 20
                Layout.bottomMargin: Theme.lg
                text: "Delete"
                iconName: "trash"
                variant: "danger"
                onClicked: confirmDelete.accept()
            }
        }
    }

    // A group's row, with the field its label is typed in.
    component GroupRow: RowLayout {
        required property var modelData
        required property int index
        property TextField labelField
    }

    component SectionLabel: Label {
        font: Theme.fontSection
        color: Theme.textSecondary
    }

    // Quick escape back to Show when Edit mode is opened without a song selected.
    VButton {
        visible: !view.session.loaded
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.verticalCenter
        anchors.topMargin: 24
        text: "Back to Show"
        iconName: "show"
        compact: true
        onClicked: view.showRequested()
    }

    SplitView {
        id: workspaceSplit
        anchors.fill: parent
        visible: view.session.loaded
        orientation: Qt.Horizontal

        handle: VSplitHandle {
            splitOrientation: Qt.Horizontal
        }

        // Pane 1: grouped slide strip + bottom Objects panel.
        SlideStrip {
            id: slideStrip
            SplitView.preferredWidth: 224
            SplitView.minimumWidth: 190
            SplitView.maximumWidth: 320
            session: view.session
            aspect: view.aspect
            activeSlideText: view.activeSlide ? view.activeSlide.text : ""
            objectSelected: view.objectSelected
            onBeforeMutate: view.applyPendingFields()
            onRegionPicked: id => {
                if (view.session.activeSlideKey === "")
                    return
                if (view.session.selectedKeys.length === 0) {
                    view.applyPendingFields()
                    view.session.selectSlide(view.session.activeSlideKey, false)
                }
                view.session.regionId = id
                view.objectSelected = true
            }
            onRegionCleared: view.objectSelected = false
        }

        // Pane 2: active slide 16:9 stage preview + bottom status bar.
        Rectangle {
            id: stagePreview
            objectName: "editStagePreview"
            SplitView.fillWidth: true
            SplitView.minimumWidth: 380
            color: Theme.bgSurfaceHover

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
                        text: view.problems
                        wrapMode: Text.WordWrap
                        color: Theme.cued
                    }
                }

                Item {
                    id: stageSurround
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            view.session.clearSelection()
                            view.objectSelected = false
                        }
                    }

                    readonly property real pad: 28
                    readonly property real availW: Math.max(120, width - pad * 2)
                    readonly property real availH: Math.max(80, height - pad * 2)
                    readonly property real fitW: Math.min(availW, availH * view.aspect)
                    readonly property real fitH: fitW / view.aspect

                    Rectangle {
                        id: slideArtboard
                        objectName: "editSlideArtboard"
                        anchors.centerIn: parent
                        width: Math.round(stageSurround.fitW)
                        height: Math.round(stageSurround.fitH)
                        color: Theme.canvasBlack
                        border.width: 1
                        border.color: Theme.borderDefault
                        clip: true

                        AudienceLyrics {
                            anchors.fill: parent
                            content: view.activeSlide ? view.activeSlide.content : view.emptyContent
                            showsLive: false
                        }

                        // Subtle 5% title-safe guide frame.
                        Rectangle {
                            anchors.fill: parent
                            anchors.leftMargin: Math.round(parent.width * 0.05)
                            anchors.rightMargin: Math.round(parent.width * 0.05)
                            anchors.topMargin: Math.round(parent.height * 0.05)
                            anchors.bottomMargin: Math.round(parent.height * 0.05)
                            color: "transparent"
                            border.width: 1
                            border.color: Theme.borderSubtle
                        }

                        // Clicking the artboard keeps or activates the slide instead of deselecting.
                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                if (view.session.selectedKeys.length === 0 && view.session.activeSlideKey !== "") {
                                    view.applyPendingFields()
                                    view.session.selectSlide(view.session.activeSlideKey, false)
                                }
                            }
                        }
                    }
                }

                // Bottom stage status bar.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 28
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
                        anchors.rightMargin: Theme.md
                        spacing: Theme.md

                        Label {
                            Layout.fillWidth: true
                            text: {
                                const total = view.session.previewSlides.length
                                if (total === 0 || !view.activeSlide)
                                    return "No slides"
                                const group = view.activeSlide.groupLabel !== "" ? (" · " + view.activeSlide.groupLabel) : ""
                                return "Slide " + (view.activeSlideIndex + 1) + " of " + total + group
                            }
                            font: Theme.fontMonoCaption
                            color: Theme.textSecondary
                            elide: Text.ElideRight
                        }

                        Label {
                            text: Math.round(1080 * view.aspect) + " × 1080"
                            font: Theme.fontMonoCaption
                            color: Theme.textTertiary
                        }

                        Label {
                            text: "Fit"
                            font: Theme.fontMonoCaption
                            color: Theme.textSecondary
                        }
                    }
                }
            }
        }

        // Pane 3: context-aware right inspector + pinned Show footer.
        Rectangle {
            id: inspectorPane
            objectName: "editInspector"
            SplitView.preferredWidth: 340
            SplitView.minimumWidth: 300
            SplitView.maximumWidth: 440
            color: Theme.bgPanel

            Rectangle {
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                width: 1
                color: Theme.borderSubtle
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.leftMargin: 1
                spacing: 0

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    // Song properties (shown when no slide is selected).
                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: Theme.md
                        visible: view.session.selectedKeys.length === 0
                        contentWidth: availableWidth
                        clip: true
                        ScrollBar.vertical: VScrollBar {}

                        ColumnLayout {
                            width: parent.width
                            spacing: Theme.sm

                            SectionLabel { text: "Song" }
                            TextField {
                                id: titleField
                                objectName: "songTitle"
                                Layout.fillWidth: true
                                font: Theme.fontTitle
                                placeholderText: "Title"
                                text: view.session.title
                                onEditingFinished: view.session.setTitle(text)
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.xs + 2
                                Label { text: "Template"; color: Theme.textSecondary; font: Theme.fontCaption }
                                ComboBox {
                                    id: templateChoice
                                    objectName: "songTemplate"
                                    Layout.fillWidth: true
                                    model: TemplateLibrary.entries.filter(t => t.kind === "lyrics")
                                    textRole: "name"
                                    valueRole: "id"
                                    currentIndex: indexOfValue(view.session.templateId)
                                    function resync() { currentIndex = Qt.binding(() => indexOfValue(view.session.templateId)) }
                                    onModelChanged: Qt.callLater(resync)
                                    displayText: currentIndex < 0 ? "Missing (built-in shows)" : currentText
                                    onActivated: view.session.templateId = currentValue
                                }
                                VButton {
                                    objectName: "songBackground"
                                    text: view.session.backgroundId !== "" ? "Bg ✓" : "Bg…"
                                    iconName: "image"
                                    compact: true
                                    onClicked: backgroundPicker.pick(view.session.backgroundId, id => view.session.backgroundId = id)
                                }
                            }

                            TextField {
                                id: authors
                                objectName: "songAuthors"
                                Layout.fillWidth: true
                                placeholderText: "Authors"
                                text: view.session.authors
                                onEditingFinished: view.applyCredits()
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.xs + 2
                                TextField {
                                    id: ccli
                                    Layout.preferredWidth: 112
                                    placeholderText: "CCLI #"
                                    text: view.session.ccliNumber
                                    onEditingFinished: view.applyCredits()
                                }
                                TextField {
                                    id: copyright
                                    Layout.fillWidth: true
                                    placeholderText: "Copyright"
                                    text: view.session.copyright
                                    onEditingFinished: view.applyCredits()
                                }
                            }

                            SectionLabel { text: "Groups"; Layout.topMargin: Theme.sm }
                            ListView {
                                id: groupList
                                objectName: "groupList"
                                Layout.fillWidth: true
                                Layout.preferredHeight: Math.max(contentHeight, 28)
                                interactive: false
                                clip: true
                                model: view.session.groups
                                spacing: Theme.xs
                                delegate: GroupRow {
                                    id: groupRow
                                    width: ListView.view.width
                                    labelField: groupLabelField
                                    spacing: Theme.xs
                                    VColorSwatch {
                                        color: groupRow.modelData.color !== "" ? groupRow.modelData.color : Theme.groupMisc
                                        tooltipText: "Group color"
                                        onClicked: {
                                            colorDialog.groupId = groupRow.modelData.id
                                            colorDialog.selectedColor = color
                                            colorDialog.open()
                                        }
                                    }
                                    TextField {
                                        id: groupLabelField
                                        objectName: "groupLabel" + groupRow.index
                                        Layout.fillWidth: true
                                        text: groupRow.modelData.label
                                        onEditingFinished: view.session.renameGroup(groupRow.modelData.id, text)
                                    }
                                    Label {
                                        text: groupRow.modelData.slideCount + (groupRow.modelData.arranged ? "" : " · off")
                                        color: groupRow.modelData.arranged ? Theme.textSecondary : Theme.cued
                                        font: Theme.fontCaption
                                    }
                                    VIconButton {
                                        iconName: "image"
                                        compact: true
                                        active: groupRow.modelData.backgroundId !== ""
                                        tooltipText: groupRow.modelData.backgroundId !== "" ? "Background (set)" : "Background…"
                                        onClicked: {
                                            const groupId = groupRow.modelData.id
                                            backgroundPicker.pick(groupRow.modelData.backgroundId, id => view.session.setGroupBackground(groupId, id))
                                        }
                                    }
                                    VIconButton {
                                        iconName: "x"
                                        compact: true
                                        tooltipText: "Remove the group"
                                        onClicked: view.session.removeGroup(groupRow.modelData.id)
                                    }
                                }
                            }

                            SectionLabel { text: "Arrangement"; Layout.topMargin: Theme.sm }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.xs
                                ComboBox {
                                    id: arrangementChoice
                                    objectName: "arrangementChoice"
                                    Layout.fillWidth: true
                                    model: view.session.arrangements
                                    textRole: "name"
                                    valueRole: "id"
                                    displayText: currentIndex < 0 ? "Groups in order" : currentText + (view.session.arrangements[currentIndex].isDefault ? " (default)" : "")
                                    currentIndex: indexOfValue(view.session.arrangementId)
                                    onActivated: view.session.arrangementId = currentValue
                                }
                                VButton { text: "New"; compact: true; onClicked: view.session.addArrangement("Arrangement " + (view.session.arrangements.length + 1)) }
                                VButton {
                                    text: "Default"
                                    compact: true
                                    enabled: arrangementChoice.currentIndex >= 0 && !view.session.arrangements[arrangementChoice.currentIndex].isDefault
                                    onClicked: view.session.makeDefaultArrangement(view.session.arrangementId)
                                }
                                VButton { text: "Del"; compact: true; enabled: arrangementChoice.currentIndex >= 0; onClicked: view.session.removeArrangement(view.session.arrangementId) }
                            }
                            TextField {
                                id: arrangementName
                                objectName: "arrangementName"
                                Layout.fillWidth: true
                                readonly property string saved: arrangementChoice.currentIndex >= 0 ? view.session.arrangements[arrangementChoice.currentIndex].name : ""
                                visible: arrangementChoice.currentIndex >= 0
                                placeholderText: "Arrangement name"
                                text: saved
                                onEditingFinished: view.session.renameArrangement(view.session.arrangementId, text)
                            }

                            // The play order, one row per step.
                            ListView {
                                objectName: "sequenceList"
                                Layout.fillWidth: true
                                Layout.preferredHeight: Math.max(contentHeight, 28)
                                interactive: false
                                clip: true
                                model: view.session.sequence
                                spacing: Theme.xs
                                delegate: Rectangle {
                                    id: step
                                    required property var modelData
                                    required property int index
                                    width: ListView.view.width
                                    height: 28
                                    radius: Theme.radiusSm
                                    color: step.modelData.color !== "" ? step.modelData.color : Theme.groupMisc
                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: Theme.sm
                                        Label { Layout.fillWidth: true; text: (step.index + 1) + ".  " + step.modelData.label; color: Theme.textOnAccent; font: Theme.fontBodyMedium; elide: Text.ElideRight }
                                        VIconButton { iconName: "chevron-up"; compact: true; tooltipText: "Earlier"; enabled: step.index > 0; onClicked: view.session.moveStep(step.index, -1) }
                                        VIconButton { iconName: "chevron-down"; compact: true; tooltipText: "Later"; enabled: step.index < view.session.sequence.length - 1; onClicked: view.session.moveStep(step.index, 1) }
                                        VIconButton { iconName: "x"; compact: true; tooltipText: "Remove from the order"; onClicked: view.session.removeStep(step.index) }
                                    }
                                }
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: Theme.xs
                                ComboBox {
                                    id: addChoice
                                    Layout.fillWidth: true
                                    model: view.session.groups
                                    textRole: "label"
                                    valueRole: "id"
                                }
                                VButton { text: "Add"; compact: true; enabled: addChoice.currentIndex >= 0; onClicked: view.session.addStep(addChoice.currentValue) }
                            }

                            VButton {
                                Layout.topMargin: Theme.md
                                text: "Delete song…"
                                variant: "ghost"
                                iconName: "trash"
                                compact: true
                                onClicked: confirmDelete.open()
                            }
                        }
                    }

                    // The selected slides' style: what they override sticks, the rest follows the template.
                    ColumnLayout {
                        objectName: "slideStyle"
                        anchors.fill: parent
                        anchors.margins: Theme.md
                        visible: view.session.selectedKeys.length > 0
                        spacing: Theme.sm

                        RowLayout {
                            Layout.fillWidth: true
                            SectionLabel {
                                Layout.fillWidth: true
                                text: view.session.selectedKeys.length === 1 ? "This slide's style" : view.session.selectedKeys.length + " slides' style"
                            }
                            VButton {
                                objectName: "resetSlides"
                                text: "Reset all"
                                compact: true
                                enabled: view.session.overriddenProperties.length > 0 || view.session.slideTransitionOverridden
                                onClicked: view.session.resetSlides()
                            }
                            VButton {
                                text: "Done"
                                compact: true
                                variant: "primary"
                                onClicked: {
                                    view.session.clearSelection()
                                    view.objectSelected = false
                                }
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            text: "Changes here apply to the selected slides only. Highlighted fields override the template; ↺ puts one back."
                            wrapMode: Text.WordWrap
                            color: Theme.textSecondary
                            font: Theme.fontCaption
                        }
                        ScrollView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            contentWidth: availableWidth
                            clip: true
                            ScrollBar.vertical: VScrollBar {}
                            ColumnLayout {
                                width: parent.width
                                spacing: Theme.sm
                                TransitionControls {
                                    objectName: "slideTransition"
                                    label: "Transition"
                                    maxMs: view.session.maxTransitionMs
                                    transition: view.session.slideTransition
                                    overridden: view.session.slideTransitionOverridden
                                    mixed: view.session.slideTransitionMixed
                                    onEdited: change => view.session.setSlideTransition(change)
                                    onResetRequested: view.session.resetSlideTransition()
                                }
                                RegionStyleControls {
                                    Layout.fillWidth: true
                                    style: view.session.slideStyle
                                    regions: view.session.regions
                                    regionId: view.session.regionId
                                    overridden: view.session.overriddenProperties
                                    mixed: view.session.mixedProperties
                                    onRegionChosen: id => view.session.regionId = id
                                    onEdited: (path, value) => view.session.setSlideProperty(path, value)
                                    onResetRequested: path => view.session.resetSlideProperty(path)
                                }
                            }
                        }
                    }
                }

                // Pinned bottom footer bar with quick return to Show mode.
                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 38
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

                        Label {
                            Layout.fillWidth: true
                            text: view.session.selectedKeys.length > 0
                                  ? (view.session.selectedKeys.length === 1 ? "1 slide selected" : view.session.selectedKeys.length + " slides selected")
                                  : (view.session.previewSlides.length + (view.session.previewSlides.length === 1 ? " slide" : " slides"))
                            font: Theme.fontCaption
                            color: Theme.textTertiary
                            elide: Text.ElideRight
                        }

                        VButton {
                            objectName: "editBackToShow"
                            text: "Show"
                            iconName: "show"
                            compact: true
                            onClicked: view.showRequested()
                        }
                    }
                }
            }
        }
    }
}
