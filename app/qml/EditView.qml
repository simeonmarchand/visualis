pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// Edit mode (#158; the editor from #44): the song's title, credits, template and background,
// its groups and arrangements, and a preview through its template. Click preview slides
// (Command or Shift for more) to override the template's style on just those (#95). The song
// and each group can have a default background (#99; a group's wins). Every change saves on
// its own; the lyrics are edited in Reflow.
SongSessionView {
    id: view
    objectName: "editView"

    readonly property bool dialogOpen: confirmDelete.visible || colorDialog.visible || backgroundPicker.visible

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

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.sm
        visible: view.session.loaded

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm
            TextField {
                id: titleField
                objectName: "songTitle"
                Layout.fillWidth: true
                font: Theme.fontTitle
                placeholderText: "Title"
                text: view.session.title
                onEditingFinished: view.session.setTitle(text)
            }
            Label { text: "Template"; color: Theme.textSecondary }
            ComboBox {
                id: templateChoice
                objectName: "songTemplate"
                Layout.preferredWidth: 180
                model: TemplateLibrary.entries.filter(t => t.kind === "lyrics")
                textRole: "name"
                valueRole: "id"
                currentIndex: indexOfValue(view.session.templateId)
                function resync() { currentIndex = Qt.binding(() => indexOfValue(view.session.templateId)) }
                // indexOfValue doesn't re-run when the list changes around the chosen one; after
                // the new list is in, so the index is looked up in it.
                onModelChanged: Qt.callLater(resync)
                // A template deleted since: the song shows with the built-in (#93).
                displayText: currentIndex < 0 ? "Missing (built-in shows)" : currentText
                onActivated: view.session.templateId = currentValue
            }
            VButton {
                objectName: "songBackground"
                text: view.session.backgroundId !== "" ? "Background ✓" : "Background…"
                iconName: "image"
                compact: true
                onClicked: backgroundPicker.pick(view.session.backgroundId, id => view.session.backgroundId = id)
            }
            VButton {
                text: "Delete song…"
                variant: "ghost"
                iconName: "trash"
                compact: true
                onClicked: confirmDelete.open()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm
            TextField { id: ccli; placeholderText: "CCLI number (optional)"; text: view.session.ccliNumber; Layout.preferredWidth: 180
                        onEditingFinished: view.applyCredits() }
            TextField { id: authors; objectName: "songAuthors"; placeholderText: "Authors"; text: view.session.authors; Layout.fillWidth: true
                        onEditingFinished: view.applyCredits() }
            TextField { id: copyright; placeholderText: "Copyright"; text: view.session.copyright; Layout.fillWidth: true
                        onEditingFinished: view.applyCredits() }
        }

        Label {
            objectName: "editorProblems"
            Layout.fillWidth: true
            visible: text !== ""
            text: view.problems
            wrapMode: Text.WordWrap
            color: Theme.cued
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.lg

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: Theme.sm
                SectionLabel { text: "Preview (" + view.session.previewSlides.length + " slides)" }
                SongPreview {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    session: view.session
                    selectable: true
                }
            }

            // The inspector: the selected slides' style, or the song's groups and arrangement.
            Item {
                Layout.preferredWidth: 380   // the slide style's controls need it
                Layout.fillHeight: true

                ColumnLayout {
                    anchors.fill: parent
                    visible: view.session.selectedKeys.length === 0
                    spacing: Theme.sm

                    SectionLabel { text: "Groups" }
                    ListView {
                        id: groupList
                        objectName: "groupList"
                        Layout.fillWidth: true
                        Layout.preferredHeight: Math.min(contentHeight, 240)
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: view.session.groups
                        spacing: Theme.xs
                        delegate: GroupRow {
                            id: groupRow
                            width: ListView.view.width
                            labelField: groupLabelField
                            spacing: Theme.xs + 2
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
                                text: groupRow.modelData.slideCount + (groupRow.modelData.slideCount === 1 ? " slide" : " slides")
                                      + (groupRow.modelData.arranged ? "" : " · not arranged")
                                color: groupRow.modelData.arranged ? Theme.textSecondary : Theme.cued
                                font: Theme.fontCaption
                            }
                            VIconButton {
                                iconName: "image"
                                active: groupRow.modelData.backgroundId !== ""
                                tooltipText: groupRow.modelData.backgroundId !== "" ? "Background (set)" : "Background…"
                                onClicked: {
                                    const groupId = groupRow.modelData.id
                                    backgroundPicker.pick(groupRow.modelData.backgroundId, id => view.session.setGroupBackground(groupId, id))
                                }
                            }
                            VIconButton {
                                iconName: "x"
                                tooltipText: "Remove the group"
                                onClicked: view.session.removeGroup(groupRow.modelData.id)
                            }
                        }
                    }

                    SectionLabel { text: "Arrangement"; Layout.topMargin: Theme.sm }
                    RowLayout {
                        spacing: Theme.xs + 2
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
                        VButton { text: "Delete"; compact: true; enabled: arrangementChoice.currentIndex >= 0; onClicked: view.session.removeArrangement(view.session.arrangementId) }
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
                        Layout.fillHeight: true
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: view.session.sequence
                        spacing: Theme.xs
                        delegate: Rectangle {
                            id: step
                            required property var modelData
                            required property int index
                            width: ListView.view.width
                            height: 30
                            radius: Theme.radiusSm
                            color: step.modelData.color !== "" ? step.modelData.color : Theme.groupMisc
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: Theme.sm
                                Label { Layout.fillWidth: true; text: (step.index + 1) + ".  " + step.modelData.label; color: Theme.textOnAccent; font: Theme.fontBodyMedium }
                                VIconButton { iconName: "chevron-up"; tooltipText: "Earlier"; enabled: step.index > 0; onClicked: view.session.moveStep(step.index, -1) }
                                VIconButton { iconName: "chevron-down"; tooltipText: "Later"; enabled: step.index < view.session.sequence.length - 1; onClicked: view.session.moveStep(step.index, 1) }
                                VIconButton { iconName: "x"; tooltipText: "Remove from the order"; onClicked: view.session.removeStep(step.index) }
                            }
                        }
                    }
                    RowLayout {
                        spacing: Theme.xs + 2
                        ComboBox {
                            id: addChoice
                            Layout.fillWidth: true
                            model: view.session.groups
                            textRole: "label"
                            valueRole: "id"
                        }
                        VButton { text: "Add to order"; compact: true; enabled: addChoice.currentIndex >= 0; onClicked: view.session.addStep(addChoice.currentValue) }
                    }
                }

                // The selected slides' style: what they override sticks, the rest follows the template.
                ColumnLayout {
                    objectName: "slideStyle"
                    anchors.fill: parent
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
                        VButton { text: "Done"; compact: true; variant: "primary"; onClicked: view.session.clearSelection() }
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
        }
    }
}
