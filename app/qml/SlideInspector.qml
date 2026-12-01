pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Edit mode's context-aware Right Inspector (#179):
// - No text object selected -> [ Song | Slide ] tabs
// - Text object selected    -> [ Box  | Text  ] tabs
// Plus a pinned bottom footer with quick return to Show mode.
Rectangle {
    id: inspector
    objectName: "editInspector"
    color: Theme.bgPanel

    required property SongEditor session
    property real aspect: 16 / 9
    property bool objectSelected: false

    // Dialog open state propagated to EditView/Main.
    readonly property bool dialogOpen: slideTextPanel.dialogOpen || objectTextPanel.dialogOpen || boxStylePanel.dialogOpen

    // Active tab inside each context.
    property string contextATab: "song"   // "song" | "slide"
    property string contextBTab: "text"   // "box"  | "text"
    property bool groupsExpanded: true
    property bool outlineExpanded: false
    property bool shadowExpanded: false
    property bool fillExpanded: false
    property bool notesExpanded: false
    property bool _syncingNotes: false
    property bool _notesDirty: false
    property string _trackedNotesSelection: ""
    property int _prevSelectedCount: 0

    readonly property int refWidth: Math.max(1, Math.round(1080 * inspector.aspect))
    readonly property int refHeight: 1080

    signal beforeMutate()
    signal backgroundPickRequested(string currentId, var onChosen)
    signal groupColorPickRequested(string groupId, color currentColor)
    signal deleteSongRequested()
    signal doneRequested()
    signal themeRequested()
    signal showRequested()

    // Track slide selection transitions so clicking a slide opens the Slide tab and clearing
    // selection returns to the Song tab cleanly.
    Connections {
        target: inspector.session
        function onSelectionChanged() {
            const n = inspector.session.selectedKeys.length
            if (n === 0)
                inspector.contextATab = "song"
            else if (inspector._prevSelectedCount === 0 && !inspector.objectSelected)
                inspector.contextATab = "slide"
            inspector._prevSelectedCount = n
            const selKey = inspector.session.selectedKeys.join(",")
            if (selKey !== inspector._trackedNotesSelection || !notesField.activeFocus) {
                inspector._trackedNotesSelection = selKey
                inspector.syncNotesField()
            }
        }
        function onChanged() {
            const n = inspector.session.selectedKeys.length
            if (n === 0 && inspector.contextATab === "slide")
                inspector.contextATab = "song"
            inspector._prevSelectedCount = n
            if (!notesField.activeFocus)
                inspector.syncNotesField()
        }
    }

    onNotesExpandedChanged: {
        if (notesExpanded)
            syncNotesField()
        else
            commitSlideNotes()
    }

    function syncNotesField() {
        inspector._syncingNotes = true
        notesField.text = inspector.session.slideNotes
        inspector._notesDirty = false
        inspector._syncingNotes = false
    }

    function commitSlideNotes() {
        if (!inspector._notesDirty || inspector.session.selectedKeys.length === 0)
            return
        inspector._notesDirty = false
        inspector.session.setSlideNotes(notesField.text)
    }

    // Reads every pending Song-tab & Slide Notes text field before any save/rename/navigation.
    function applyPendingFields() {
        commitSlideNotes()
        const t = titleField.text, c = ccli.text, a = authors.text, r = copyright.text
        const groups = []
        for (let i = 0; i < groupList.count; ++i) {
            const row = groupList.itemAtIndex(i) as GroupRow
            if (row && row.labelField.text !== row.modelData.label)
                groups.push({ id: row.modelData.id, label: row.labelField.text })
        }
        const arrangement = arrangementChoice.currentIndex >= 0 && arrangementName.text !== arrangementName.saved
            ? { id: inspector.session.arrangementId, name: arrangementName.text } : null
        for (const g of groups)
            inspector.session.renameGroup(g.id, g.label)
        if (arrangement)
            inspector.session.renameArrangement(arrangement.id, arrangement.name)
        inspector.session.setTitle(t)
        inspector.session.setCredits(c, a, r)
    }

    function applyCredits() {
        inspector.session.setCredits(ccli.text, authors.text, copyright.text)
    }

    component GroupRow: RowLayout {
        required property var modelData
        required property int index
        property TextField labelField
    }

    component SectionLabel: Label {
        font: Theme.fontSection
        color: Theme.textSecondary
    }

    // Left hairline border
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

        // Context-aware top tab bar: [ Song | Slide ] or [ Box | Text ].
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 42
            color: Theme.bgWindow

            VSegmentedControl {
                id: inspectorTabs
                objectName: "inspectorTabs"
                anchors.fill: parent
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.md
                anchors.topMargin: Theme.xs + 2
                anchors.bottomMargin: Theme.xs + 2
                compact: true
                segmentFocusPolicy: Qt.NoFocus
                model: inspector.objectSelected
                    ? [{ text: "Box", value: "box" }, { text: "Text", value: "text" }]
                    : [{ text: "Song", value: "song" }, { text: "Slide", value: "slide" }]
                currentIndex: inspector.objectSelected
                    ? (inspector.contextBTab === "box" ? 0 : 1)
                    : (inspector.contextATab === "song" ? 0 : 1)
                onActivated: idx => {
                    if (inspector.objectSelected) {
                        inspector.contextBTab = idx === 0 ? "box" : "text"
                    } else if (idx === 0) {
                        inspector.contextATab = "song"
                    } else {
                        inspector.beforeMutate()
                        if (inspector.session.selectedKeys.length === 0 && inspector.session.activeSlideKey !== "")
                            inspector.session.selectSlide(inspector.session.activeSlideKey, false)
                        if (inspector.session.selectedKeys.length > 0)
                            inspector.contextATab = "slide"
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

        // Tab content stack.
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            // Context A1: Song tab (Appearance, Credits, collapsible Groups & Arrangements, Delete).
            ScrollView {
                objectName: "songInspectorTab"
                anchors.fill: parent
                anchors.margins: Theme.md
                visible: !inspector.objectSelected && inspector.contextATab === "song"
                contentWidth: availableWidth
                clip: true
                ScrollBar.vertical: VScrollBar {}

                ColumnLayout {
                    width: parent.width
                    spacing: Theme.sm

                    SectionLabel { text: "Appearance" }

                    VInspectorRow {
                        Layout.fillWidth: true
                        label: "Template"
                        labelWidth: 74
                        showReset: false

                        ComboBox {
                            id: templateChoice
                            objectName: "songTemplate"
                            Layout.fillWidth: true
                            model: TemplateLibrary.entries.filter(t => t.kind === "lyrics")
                            textRole: "name"
                            valueRole: "id"
                            currentIndex: indexOfValue(inspector.session.templateId)
                            function resync() { currentIndex = Qt.binding(() => indexOfValue(inspector.session.templateId)) }
                            onModelChanged: Qt.callLater(resync)
                            displayText: currentIndex < 0 ? "Missing (built-in shows)" : currentText
                            onActivated: inspector.session.templateId = currentValue
                        }

                        VIconButton {
                            objectName: "openThemeFromEdit"
                            iconName: "palette"
                            compact: true
                            focusPolicy: Qt.NoFocus
                            tooltipText: "Edit templates in Theme mode"
                            onClicked: inspector.themeRequested()
                        }
                    }

                    VInspectorRow {
                        Layout.fillWidth: true
                        label: "Background"
                        labelWidth: 74
                        showReset: false

                        VButton {
                            objectName: "songBackground"
                            Layout.fillWidth: true
                            text: inspector.session.backgroundId !== "" ? "Background set ✓" : "Choose background…"
                            iconName: "image"
                            compact: true
                            onClicked: inspector.backgroundPickRequested(
                                inspector.session.backgroundId,
                                id => inspector.session.backgroundId = id)
                        }
                    }

                    VInspectorRow {
                        Layout.fillWidth: true
                        label: "Size"
                        labelWidth: 74
                        showReset: false

                        Label {
                            Layout.fillWidth: true
                            text: inspector.refWidth + " × " + inspector.refHeight
                            font: Theme.fontMonoCaption
                            color: Theme.textSecondary
                        }
                    }

                    VInspectorRow {
                        Layout.fillWidth: true
                        label: "Transition"
                        labelWidth: 74
                        showReset: false

                        Label {
                            Layout.fillWidth: true
                            text: inspector.session.templateTransitionText
                            font: Theme.fontCaption
                            color: Theme.textSecondary
                        }
                    }

                    SectionLabel { text: "Credits"; Layout.topMargin: Theme.sm }

                    TextField {
                        id: titleField
                        objectName: "songTitle"
                        Layout.fillWidth: true
                        font: Theme.fontTitle
                        placeholderText: "Title"
                        text: inspector.session.title
                        onEditingFinished: inspector.session.setTitle(text)
                    }

                    TextField {
                        id: authors
                        objectName: "songAuthors"
                        Layout.fillWidth: true
                        placeholderText: "Authors"
                        text: inspector.session.authors
                        onEditingFinished: inspector.applyCredits()
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.xs + 2
                        TextField {
                            id: ccli
                            Layout.preferredWidth: 112
                            placeholderText: "CCLI #"
                            text: inspector.session.ccliNumber
                            onEditingFinished: inspector.applyCredits()
                        }
                        TextField {
                            id: copyright
                            Layout.fillWidth: true
                            placeholderText: "Copyright"
                            text: inspector.session.copyright
                            onEditingFinished: inspector.applyCredits()
                        }
                    }

                    // Collapsible Groups & Arrangements section (expanded by default).
                    Rectangle {
                        Layout.fillWidth: true
                        Layout.topMargin: Theme.sm
                        implicitHeight: 28
                        radius: Theme.radiusSm
                        color: grpHdrHover.hovered ? Theme.bgSurfaceHover : Theme.bgSurface

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: Theme.sm
                            anchors.rightMargin: Theme.sm
                            spacing: Theme.xs

                            VIcon {
                                name: inspector.groupsExpanded ? "chevron-down" : "chevron-right"
                                size: 12
                                color: Theme.textSecondary
                            }
                            Label {
                                Layout.fillWidth: true
                                text: "Groups & Arrangements"
                                font: Theme.fontBodyMedium
                                color: Theme.textPrimary
                            }
                            Label {
                                text: String(inspector.session.groups.length)
                                font: Theme.fontMonoCaption
                                color: Theme.textTertiary
                            }
                        }

                        HoverHandler { id: grpHdrHover }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: inspector.groupsExpanded = !inspector.groupsExpanded
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        visible: inspector.groupsExpanded
                        spacing: Theme.sm

                        ListView {
                            id: groupList
                            objectName: "groupList"
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.max(contentHeight, 28)
                            interactive: false
                            clip: true
                            model: inspector.session.groups
                            spacing: Theme.xs
                            delegate: GroupRow {
                                id: groupRow
                                width: ListView.view.width
                                labelField: groupLabelField
                                spacing: Theme.xs
                                VColorSwatch {
                                    color: groupRow.modelData.color !== "" ? groupRow.modelData.color : Theme.groupMisc
                                    tooltipText: "Group color"
                                    onClicked: inspector.groupColorPickRequested(groupRow.modelData.id, color)
                                }
                                TextField {
                                    id: groupLabelField
                                    objectName: "groupLabel" + groupRow.index
                                    Layout.fillWidth: true
                                    text: groupRow.modelData.label
                                    onEditingFinished: inspector.session.renameGroup(groupRow.modelData.id, text)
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
                                        inspector.backgroundPickRequested(
                                            groupRow.modelData.backgroundId,
                                            id => inspector.session.setGroupBackground(groupId, id))
                                    }
                                }
                                VIconButton {
                                    iconName: "x"
                                    compact: true
                                    tooltipText: "Remove the group"
                                    onClicked: inspector.session.removeGroup(groupRow.modelData.id)
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.xs
                            ComboBox {
                                id: arrangementChoice
                                objectName: "arrangementChoice"
                                Layout.fillWidth: true
                                model: inspector.session.arrangements
                                textRole: "name"
                                valueRole: "id"
                                displayText: currentIndex < 0 ? "Groups in order" : currentText + (inspector.session.arrangements[currentIndex].isDefault ? " (default)" : "")
                                currentIndex: indexOfValue(inspector.session.arrangementId)
                                onActivated: inspector.session.arrangementId = currentValue
                            }
                            VButton { text: "New"; compact: true; onClicked: inspector.session.addArrangement("Arrangement " + (inspector.session.arrangements.length + 1)) }
                            VButton {
                                text: "Default"
                                compact: true
                                enabled: arrangementChoice.currentIndex >= 0 && !inspector.session.arrangements[arrangementChoice.currentIndex].isDefault
                                onClicked: inspector.session.makeDefaultArrangement(inspector.session.arrangementId)
                            }
                            VButton { text: "Del"; compact: true; enabled: arrangementChoice.currentIndex >= 0; onClicked: inspector.session.removeArrangement(inspector.session.arrangementId) }
                        }

                        TextField {
                            id: arrangementName
                            objectName: "arrangementName"
                            Layout.fillWidth: true
                            readonly property string saved: arrangementChoice.currentIndex >= 0 ? inspector.session.arrangements[arrangementChoice.currentIndex].name : ""
                            visible: arrangementChoice.currentIndex >= 0
                            placeholderText: "Arrangement name"
                            text: saved
                            onEditingFinished: inspector.session.renameArrangement(inspector.session.arrangementId, text)
                        }

                        ListView {
                            objectName: "sequenceList"
                            Layout.fillWidth: true
                            Layout.preferredHeight: Math.max(contentHeight, 28)
                            interactive: false
                            clip: true
                            model: inspector.session.sequence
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
                                    VIconButton { iconName: "chevron-up"; compact: true; tooltipText: "Earlier"; enabled: step.index > 0; onClicked: inspector.session.moveStep(step.index, -1) }
                                    VIconButton { iconName: "chevron-down"; compact: true; tooltipText: "Later"; enabled: step.index < inspector.session.sequence.length - 1; onClicked: inspector.session.moveStep(step.index, 1) }
                                    VIconButton { iconName: "x"; compact: true; tooltipText: "Remove from the order"; onClicked: inspector.session.removeStep(step.index) }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: Theme.xs
                            ComboBox {
                                id: addChoice
                                Layout.fillWidth: true
                                model: inspector.session.groups
                                textRole: "label"
                                valueRole: "id"
                            }
                            VButton { text: "Add"; compact: true; enabled: addChoice.currentIndex >= 0; onClicked: inspector.session.addStep(addChoice.currentValue) }
                        }
                    }

                    VButton {
                        Layout.topMargin: Theme.md
                        text: "Delete song…"
                        variant: "ghost"
                        iconName: "trash"
                        compact: true
                        onClicked: inspector.deleteSongRequested()
                    }
                }
            }

            // Context A2: Slide tab (preserves objectName "slideStyle" for tst_songeditor).
            ColumnLayout {
                objectName: "slideStyle"
                anchors.fill: parent
                anchors.margins: Theme.md
                visible: !inspector.objectSelected && inspector.contextATab === "slide" && inspector.session.selectedKeys.length > 0
                spacing: Theme.sm

                RowLayout {
                    Layout.fillWidth: true
                    SectionLabel {
                        Layout.fillWidth: true
                        text: inspector.session.selectedKeys.length === 1 ? "Slide overrides" : inspector.session.selectedKeys.length + " slides"
                    }
                    VButton {
                        objectName: "resetSlides"
                        text: "Reset all"
                        compact: true
                        enabled: inspector.session.overriddenProperties.length > 0 || inspector.session.slideTransitionOverridden
                        onClicked: inspector.session.resetSlides()
                    }
                    VButton {
                        text: "Done"
                        compact: true
                        variant: "primary"
                        onClicked: inspector.doneRequested()
                    }
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.vertical: VScrollBar {}

                    ColumnLayout {
                        width: parent.width
                        spacing: Theme.md

                        // Slide metadata (#180): Enabled & per-slide Background override.
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: Theme.sm

                            VInspectorRow {
                                Layout.fillWidth: true
                                label: "Enabled"
                                labelWidth: 74
                                overridden: !inspector.session.slideEnabled
                                mixed: inspector.session.slideEnabledMixed
                                showReset: false

                                CheckBox {
                                    objectName: "slideEnabledCheck"
                                    checked: inspector.session.slideEnabled
                                    onClicked: inspector.session.setSlideEnabled(checked)
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: inspector.session.slideEnabled ? "Shown in Show mode" : "Skipped in Show mode"
                                    font: Theme.fontCaption
                                    color: inspector.session.slideEnabled ? Theme.textTertiary : Theme.cued
                                    elide: Text.ElideRight
                                }
                            }

                            VInspectorRow {
                                Layout.fillWidth: true
                                label: "Background"
                                labelWidth: 74
                                overridden: inspector.session.slideBackgroundId !== ""
                                mixed: inspector.session.slideBackgroundMixed
                                resetObjectName: "reset_slideBackground"
                                resetTooltip: "Clear slide background"
                                onResetRequested: inspector.session.setSlideBackground("")

                                VButton {
                                    objectName: "slideBackgroundButton"
                                    Layout.fillWidth: true
                                    compact: true
                                    iconName: "image"
                                    text: inspector.session.slideBackgroundMixed
                                          ? "Mixed backgrounds…"
                                          : (inspector.session.slideBackgroundId !== "" ? "Background set ✓" : "Choose background…")
                                    onClicked: inspector.backgroundPickRequested(
                                        inspector.session.slideBackgroundId,
                                        id => inspector.session.setSlideBackground(id))
                                }
                            }
                        }

                        TransitionControls {
                            objectName: "slideTransition"
                            label: "Transition"
                            maxMs: inspector.session.maxTransitionMs
                            transition: inspector.session.slideTransition
                            overridden: inspector.session.slideTransitionOverridden
                            mixed: inspector.session.slideTransitionMixed
                            onEdited: change => inspector.session.setSlideTransition(change)
                            onResetRequested: inspector.session.resetSlideTransition()
                        }

                        TextStylePanel {
                            id: slideTextPanel
                            Layout.fillWidth: true
                            style: inspector.session.slideStyle
                            regions: inspector.session.regions
                            regionId: inspector.session.regionId
                            overridden: inspector.session.overriddenProperties
                            mixed: inspector.session.mixedProperties
                            hasCopiedStyle: inspector.session.hasCopiedStyle
                            refHeight: inspector.refHeight
                            outlineExpanded: inspector.outlineExpanded
                            shadowExpanded: inspector.shadowExpanded
                            onRegionChosen: id => {
                                inspector.beforeMutate()
                                inspector.session.regionId = id
                            }
                            onEdited: (path, value) => inspector.session.setSlideProperty(path, value)
                            onTextSizeEdited: (sz, fixed) => inspector.session.setSlideTextSize(sz, fixed)
                            onFixedScalingToggled: fixed => inspector.session.setSlideFixedScaling(fixed)
                            onResetRequested: path => inspector.session.resetSlideProperty(path)
                            onCopyStyleRequested: inspector.session.copySlideStyle()
                            onPasteStyleRequested: inspector.session.pasteSlideStyle()
                            onOutlineToggled: inspector.outlineExpanded = !inspector.outlineExpanded
                            onShadowToggled: inspector.shadowExpanded = !inspector.shadowExpanded
                        }
                    }
                }
            }

            // Context B1: Box tab (Quick Align + X/Y/W/H in reference px).
            ColumnLayout {
                objectName: "boxInspectorTab"
                anchors.fill: parent
                anchors.margins: Theme.md
                visible: inspector.objectSelected && inspector.contextBTab === "box"
                spacing: Theme.sm

                RowLayout {
                    Layout.fillWidth: true
                    SectionLabel {
                        Layout.fillWidth: true
                        text: "Box layout"
                    }
                    VButton {
                        text: "Done"
                        compact: true
                        variant: "primary"
                        onClicked: inspector.doneRequested()
                    }
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.vertical: VScrollBar {}

                    BoxStylePanel {
                        id: boxStylePanel
                        width: parent.width
                        style: inspector.session.slideStyle
                        overridden: inspector.session.overriddenProperties
                        mixed: inspector.session.mixedProperties
                        refWidth: inspector.refWidth
                        refHeight: inspector.refHeight
                        fillExpanded: inspector.fillExpanded
                        onAlignRequested: edge => inspector.session.alignSelectedFrame(edge)
                        onEdited: (path, value) => inspector.session.setSlideProperty(path, value)
                        onResetRequested: path => inspector.session.resetSlideProperty(path)
                        onResetBoxRequested: inspector.session.resetSlideFrame()
                        onFillToggled: inspector.fillExpanded = !inspector.fillExpanded
                    }
                }
            }

            // Context B2: Text tab (Copy/Paste Style, Font, Size, Color, Alignment, Outline, Shadow).
            ColumnLayout {
                objectName: "textInspectorTab"
                anchors.fill: parent
                anchors.margins: Theme.md
                visible: inspector.objectSelected && inspector.contextBTab === "text"
                spacing: Theme.sm

                RowLayout {
                    Layout.fillWidth: true
                    SectionLabel {
                        Layout.fillWidth: true
                        text: inspector.session.selectedKeys.length === 1 ? "Text style" : inspector.session.selectedKeys.length + " slides · Text"
                    }
                    VButton {
                        text: "Reset all"
                        compact: true
                        enabled: inspector.session.overriddenProperties.length > 0 || inspector.session.slideTransitionOverridden
                        onClicked: inspector.session.resetSlides()
                    }
                    VButton {
                        text: "Done"
                        compact: true
                        variant: "primary"
                        onClicked: inspector.doneRequested()
                    }
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.vertical: VScrollBar {}

                    TextStylePanel {
                        id: objectTextPanel
                        width: parent.width
                        style: inspector.session.slideStyle
                        regions: inspector.session.regions
                        regionId: inspector.session.regionId
                        overridden: inspector.session.overriddenProperties
                        mixed: inspector.session.mixedProperties
                        hasCopiedStyle: inspector.session.hasCopiedStyle
                        refHeight: inspector.refHeight
                        outlineExpanded: inspector.outlineExpanded
                        shadowExpanded: inspector.shadowExpanded
                        onRegionChosen: id => {
                            inspector.beforeMutate()
                            inspector.session.regionId = id
                        }
                        onEdited: (path, value) => inspector.session.setSlideProperty(path, value)
                        onTextSizeEdited: (sz, fixed) => inspector.session.setSlideTextSize(sz, fixed)
                        onFixedScalingToggled: fixed => inspector.session.setSlideFixedScaling(fixed)
                        onResetRequested: path => inspector.session.resetSlideProperty(path)
                        onCopyStyleRequested: inspector.session.copySlideStyle()
                        onPasteStyleRequested: inspector.session.pasteSlideStyle()
                        onOutlineToggled: inspector.outlineExpanded = !inspector.outlineExpanded
                        onShadowToggled: inspector.shadowExpanded = !inspector.shadowExpanded
                    }
                }
            }
        }

        // Collapsible Slide Notes drawer (#180) feeding Stage Display RegionSource::Notes.
        Rectangle {
            id: notesDrawer
            objectName: "slideNotesDrawer"
            Layout.fillWidth: true
            Layout.preferredHeight: inspector.notesExpanded ? 132 : 0
            visible: inspector.notesExpanded
            color: Theme.bgWindow

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Theme.borderSubtle
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: 1
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.sm
                anchors.bottomMargin: Theme.sm
                spacing: Theme.xs

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.xs
                    spacing: Theme.xs

                    Label {
                        text: inspector.session.slideNotesMixed ? "Slide Notes (mixed)" : "Slide Notes"
                        font.family: Theme.fontSection.family
                        font.pixelSize: Theme.fontSection.pixelSize
                        font.weight: Theme.fontSection.weight
                        font.italic: inspector.session.slideNotesMixed
                        color: Theme.textSecondary
                        Layout.fillWidth: true
                    }

                    Label {
                        visible: inspector.session.selectedKeys.length > 0
                        text: notesField.text.length + "/" + inspector.session.maxSlideNotesLength
                        font: Theme.fontMonoCaption
                        color: notesField.text.length >= inspector.session.maxSlideNotesLength ? Theme.cued : Theme.textTertiary
                    }

                    VIconButton {
                        iconName: "x"
                        compact: true
                        focusPolicy: Qt.NoFocus
                        tooltipText: "Hide slide notes"
                        onClicked: inspector.notesExpanded = false
                    }
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    ScrollBar.vertical: VScrollBar {}

                    TextArea {
                        id: notesField
                        objectName: "slideNotesField"
                        wrapMode: TextArea.Wrap
                        enabled: inspector.session.selectedKeys.length > 0
                        placeholderText: inspector.session.selectedKeys.length > 0
                                         ? "Stage display notes for selected slide…"
                                         : "Select a slide to add stage notes"
                        font: Theme.fontBody
                        color: Theme.textPrimary
                        selectByMouse: true

                        onTextChanged: {
                            if (inspector._syncingNotes)
                                return
                            const limit = inspector.session.maxSlideNotesLength
                            if (text.length > limit) {
                                const pos = Math.min(cursorPosition, limit)
                                text = text.slice(0, limit)
                                cursorPosition = pos
                            }
                            inspector._notesDirty = true
                        }
                        onActiveFocusChanged: {
                            if (!activeFocus)
                                inspector.commitSlideNotes()
                        }
                    }
                }
            }
        }

        // Pinned bottom footer bar with Slide Notes drawer toggle and quick return to Show mode.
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
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm
                spacing: Theme.xs + 2

                VButton {
                    objectName: "slideNotesToggle"
                    text: "Slide Notes"
                    iconName: "file-text"
                    compact: true
                    variant: inspector.notesExpanded ? "primary" : "ghost"
                    onClicked: {
                        if (!inspector.notesExpanded) {
                            if (inspector.session.selectedKeys.length === 0 && inspector.session.activeSlideKey !== "") {
                                inspector.beforeMutate()
                                inspector.session.selectSlide(inspector.session.activeSlideKey, false)
                            }
                        } else {
                            inspector.commitSlideNotes()
                        }
                        inspector.notesExpanded = !inspector.notesExpanded
                    }
                }

                Label {
                    Layout.fillWidth: true
                    text: inspector.session.selectedKeys.length > 0
                          ? (inspector.session.selectedKeys.length === 1 ? "1 selected" : inspector.session.selectedKeys.length + " selected")
                          : (inspector.session.previewSlides.length + (inspector.session.previewSlides.length === 1 ? " slide" : " slides"))
                    font: Theme.fontCaption
                    color: Theme.textTertiary
                    elide: Text.ElideRight
                }

                VButton {
                    objectName: "editBackToShow"
                    text: "Show"
                    iconName: "show"
                    compact: true
                    onClicked: inspector.showRequested()
                }
            }
        }
    }
}
