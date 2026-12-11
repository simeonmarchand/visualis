pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The Song tab of Edit's inspector (#181): what a song has beyond its slides. Template,
// default background, credits, Groups & Arrangements, and Delete. SlideEditorShell shows it
// as the document panel; EditView supplies it.
ColumnLayout {
    id: panel
    objectName: "songDocumentPanel"
    spacing: Theme.sm

    required property SongEditor session
    property int refWidth: 1920
    property int refHeight: 1080
    property bool groupsExpanded: true

    signal backgroundPickRequested(string currentId, var onChosen)
    signal groupColorPickRequested(string groupId, color currentColor)
    signal deleteSongRequested()
    signal themeRequested()

    // Reads every field typed in but not yet applied, before a save, a rename or leaving.
    function applyPendingFields() {
        const t = titleField.text, c = ccli.text, a = authors.text, r = copyright.text
        const groups = []
        for (let i = 0; i < groupList.count; ++i) {
            const row = groupList.itemAtIndex(i) as GroupRow
            if (row && row.labelField.text !== row.modelData.label)
                groups.push({ id: row.modelData.id, label: row.labelField.text })
        }
        const arrangement = arrangementChoice.currentIndex >= 0 && arrangementName.text !== arrangementName.saved
            ? { id: panel.session.arrangementId, name: arrangementName.text } : null
        for (const g of groups)
            panel.session.renameGroup(g.id, g.label)
        if (arrangement)
            panel.session.renameArrangement(arrangement.id, arrangement.name)
        panel.session.setTitle(t)
        panel.session.setCredits(c, a, r)
    }

    function applyCredits() {
        panel.session.setCredits(ccli.text, authors.text, copyright.text)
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
            currentIndex: indexOfValue(panel.session.templateId)
            function resync() { currentIndex = Qt.binding(() => indexOfValue(panel.session.templateId)) }
            onModelChanged: Qt.callLater(resync)
            displayText: currentIndex < 0 ? "Missing (built-in shows)" : currentText
            onActivated: panel.session.templateId = currentValue
        }

        VIconButton {
            objectName: "openThemeFromEdit"
            iconName: "palette"
            compact: true
            focusPolicy: Qt.NoFocus
            tooltipText: "Edit templates in Theme mode"
            onClicked: panel.themeRequested()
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
            text: panel.session.backgroundId !== "" ? "Background set ✓" : "Choose background…"
            iconName: "image"
            compact: true
            onClicked: panel.backgroundPickRequested(
                panel.session.backgroundId,
                id => panel.session.backgroundId = id)
        }
    }

    VInspectorRow {
        Layout.fillWidth: true
        label: "Size"
        labelWidth: 74
        showReset: false

        Label {
            Layout.fillWidth: true
            text: panel.refWidth + " × " + panel.refHeight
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
            text: panel.session.templateTransitionText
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
        text: panel.session.title
        onEditingFinished: panel.session.setTitle(text)
    }

    TextField {
        id: authors
        objectName: "songAuthors"
        Layout.fillWidth: true
        placeholderText: "Authors"
        text: panel.session.authors
        onEditingFinished: panel.applyCredits()
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.xs + 2
        TextField {
            id: ccli
            Layout.preferredWidth: 112
            placeholderText: "CCLI #"
            text: panel.session.ccliNumber
            onEditingFinished: panel.applyCredits()
        }
        TextField {
            id: copyright
            Layout.fillWidth: true
            placeholderText: "Copyright"
            text: panel.session.copyright
            onEditingFinished: panel.applyCredits()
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
                name: panel.groupsExpanded ? "chevron-down" : "chevron-right"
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
                text: String(panel.session.groups.length)
                font: Theme.fontMonoCaption
                color: Theme.textTertiary
            }
        }

        HoverHandler { id: grpHdrHover }
        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.PointingHandCursor
            onClicked: panel.groupsExpanded = !panel.groupsExpanded
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        visible: panel.groupsExpanded
        spacing: Theme.sm

        ListView {
            id: groupList
            objectName: "groupList"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(contentHeight, 28)
            interactive: false
            clip: true
            model: panel.session.groups
            spacing: Theme.xs
            delegate: GroupRow {
                id: groupRow
                width: ListView.view.width
                labelField: groupLabelField
                spacing: Theme.xs
                VColorSwatch {
                    objectName: "groupColorSwatch_" + groupRow.index
                    color: Theme.groupFill(groupRow.modelData.color)
                    tooltipText: "Group color"
                    onClicked: panel.groupColorPickRequested(groupRow.modelData.id, color)
                }
                TextField {
                    id: groupLabelField
                    objectName: "groupLabel" + groupRow.index
                    Layout.fillWidth: true
                    text: groupRow.modelData.label
                    onEditingFinished: panel.session.renameGroup(groupRow.modelData.id, text)
                }
                Label {
                    text: groupRow.modelData.slideCount + (groupRow.modelData.arranged ? "" : " · off")
                    color: groupRow.modelData.arranged ? Theme.textSecondary : Theme.warning
                    font: Theme.fontCaption
                }
                VIconButton {
                    iconName: "image"
                    compact: true
                    active: groupRow.modelData.backgroundId !== ""
                    tooltipText: groupRow.modelData.backgroundId !== "" ? "Background (set)" : "Background…"
                    onClicked: {
                        const groupId = groupRow.modelData.id
                        panel.backgroundPickRequested(
                            groupRow.modelData.backgroundId,
                            id => panel.session.setGroupBackground(groupId, id))
                    }
                }
                VIconButton {
                    iconName: "x"
                    compact: true
                    tooltipText: "Remove the group"
                    onClicked: panel.session.removeGroup(groupRow.modelData.id)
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
                model: panel.session.arrangements
                textRole: "name"
                valueRole: "id"
                displayText: currentIndex < 0 ? "Groups in order" : currentText + (panel.session.arrangements[currentIndex].isDefault ? " (default)" : "")
                currentIndex: indexOfValue(panel.session.arrangementId)
                onActivated: panel.session.arrangementId = currentValue
            }
            VButton { text: "New"; compact: true; onClicked: panel.session.addArrangement("Arrangement " + (panel.session.arrangements.length + 1)) }
            VButton {
                text: "Default"
                compact: true
                enabled: arrangementChoice.currentIndex >= 0 && !panel.session.arrangements[arrangementChoice.currentIndex].isDefault
                onClicked: panel.session.makeDefaultArrangement(panel.session.arrangementId)
            }
            VButton { text: "Del"; compact: true; enabled: arrangementChoice.currentIndex >= 0; onClicked: panel.session.removeArrangement(panel.session.arrangementId) }
        }

        TextField {
            id: arrangementName
            objectName: "arrangementName"
            Layout.fillWidth: true
            readonly property string saved: arrangementChoice.currentIndex >= 0 ? panel.session.arrangements[arrangementChoice.currentIndex].name : ""
            visible: arrangementChoice.currentIndex >= 0
            placeholderText: "Arrangement name"
            text: saved
            onEditingFinished: panel.session.renameArrangement(panel.session.arrangementId, text)
        }

        ListView {
            objectName: "sequenceList"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(contentHeight, 28)
            interactive: false
            clip: true
            model: panel.session.sequence
            spacing: Theme.xs
            delegate: Rectangle {
                id: step
                required property var modelData
                required property int index
                objectName: "sequenceStep_" + index
                width: ListView.view.width
                height: 28
                radius: Theme.radiusSm
                color: Theme.groupFill(step.modelData.color)
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.sm
                    Label { Layout.fillWidth: true; text: (step.index + 1) + ".  " + step.modelData.label; color: Theme.groupLabelTextOn(step.color); font: Theme.fontBodyMedium; elide: Text.ElideRight }
                    VIconButton { iconName: "chevron-up"; compact: true; tooltipText: "Earlier"; enabled: step.index > 0; onClicked: panel.session.moveStep(step.index, -1) }
                    VIconButton { iconName: "chevron-down"; compact: true; tooltipText: "Later"; enabled: step.index < panel.session.sequence.length - 1; onClicked: panel.session.moveStep(step.index, 1) }
                    VIconButton { iconName: "x"; compact: true; tooltipText: "Remove from the order"; onClicked: panel.session.removeStep(step.index) }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.xs
            ComboBox {
                id: addChoice
                Layout.fillWidth: true
                model: panel.session.groups
                textRole: "label"
                valueRole: "id"
            }
            VButton { text: "Add"; compact: true; enabled: addChoice.currentIndex >= 0; onClicked: panel.session.addStep(addChoice.currentValue) }
        }
    }

    VButton {
        Layout.topMargin: Theme.md
        text: "Delete song…"
        variant: "ghost"
        iconName: "trash"
        compact: true
        onClicked: panel.deleteSongRequested()
    }
}
