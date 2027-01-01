pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The Song tab of Edit's inspector (#181): what a song has beyond its slides. Template,
// default background, credits and other details (#403), artwork, Groups & Arrangements,
// and Delete. SlideEditorShell shows it as the document panel; EditView supplies it.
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

    // The artwork's asset in the form MediaLibrary.assets uses. It is {} when the song has no
    // artwork or the asset no longer exists.
    // The binding uses `revision`'s value so it re-evaluates when the library's assets change.
    // A bare `void MediaLibrary.revision` statement left the binding without the dependency.
    readonly property var artwork: MediaLibrary.revision >= 0 ? MediaLibrary.asset(panel.session.artworkId) : ({})

    function typedCredits() {
        return { ccliNumber: ccli.text, authors: authors.text, copyright: copyright.text, artist: artist.text,
                 album: album.text, publisher: publisher.text, year: year.text }
    }

    // Reads every field typed in but not yet applied, before a save, a rename or leaving.
    function applyPendingFields() {
        const t = titleField.text, credits = panel.typedCredits()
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
        panel.session.setCredits(credits)
    }

    function applyCredits() {
        panel.session.setCredits(panel.typedCredits())
    }

    function pickGroupBackground(group: var) {
        panel.backgroundPickRequested(group.backgroundId, id => panel.session.setGroupBackground(group.id, id))
    }

    // The field in a group's row that has the group's name.
    function groupField(groupId: string): TextField {
        panel.groupsExpanded = true
        groupList.forceLayout()
        const row = groupList.itemAtIndex(panel.session.groups.findIndex(g => g.id === groupId)) as GroupRow
        return row?.labelField ?? null
    }

    // Each of these asks first if it would take the live slide's group off the screen (#580).
    function removeGroup(groupId: string, label: string) {
        const songId = panel.session.songId
        airEditDialog.run("Remove the group \"" + label + "\"?", "Remove",
                          air => air.removingGroup(songId, groupId),
                          () => panel.session.removeGroup(groupId))
    }

    function removeStep(index: int, groupId: string, label: string) {
        const songId = panel.session.songId, arrangementId = panel.session.arrangementId
        airEditDialog.run("Remove \"" + label + "\" from the order?", "Remove",
                          air => air.removingStep(songId, arrangementId, groupId, panel.session.sequence,
                                                  panel.session.arrangements),
                          () => {
                              if (panel.session.sequence[index]?.groupId === groupId)
                                  panel.session.removeStep(index)
                          })
    }

    AirEditDialog {
        id: airEditDialog
        objectName: "removeLiveGroupDialog"
    }

    ArrangementDeleteDialog {
        id: arrangementDeleteDialog
        objectName: "editArrangementDeleteDialog"
        undoNote: "Undo brings it back."
        onAccepted: {
            if (panel.session.songId === songId)
                panel.session.removeArrangement(arrangementId)
        }
    }

    ArrangementDefaultDialog {
        id: arrangementDefaultDialog
        objectName: "editArrangementDefaultDialog"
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

        VComboBox {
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
        text: panel.session.credits.authors
        onEditingFinished: panel.applyCredits()
    }

    TextField {
        id: artist
        objectName: "songArtist"
        Layout.fillWidth: true
        placeholderText: "Artist"
        text: panel.session.credits.artist
        onEditingFinished: panel.applyCredits()
    }

    TextField {
        id: album
        objectName: "songAlbum"
        Layout.fillWidth: true
        placeholderText: "Album"
        text: panel.session.credits.album
        onEditingFinished: panel.applyCredits()
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.xs + 2
        TextField {
            id: publisher
            objectName: "songPublisher"
            Layout.fillWidth: true
            placeholderText: "Publisher"
            text: panel.session.credits.publisher
            onEditingFinished: panel.applyCredits()
        }
        TextField {
            id: year
            objectName: "songYear"
            Layout.preferredWidth: 72
            placeholderText: "Year"
            text: panel.session.credits.year
            onEditingFinished: panel.applyCredits()
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.xs + 2
        TextField {
            id: ccli
            Layout.preferredWidth: 112
            placeholderText: "CCLI #"
            text: panel.session.credits.ccliNumber
            onEditingFinished: panel.applyCredits()
        }
        TextField {
            id: copyright
            Layout.fillWidth: true
            placeholderText: "Copyright"
            text: panel.session.credits.copyright
            onEditingFinished: panel.applyCredits()
        }
    }

    VInspectorRow {
        Layout.fillWidth: true
        label: "Artwork"
        labelWidth: 74
        showReset: false

        Image {
            objectName: "songArtworkThumbnail"
            Layout.preferredWidth: 40
            Layout.preferredHeight: 40
            visible: source.toString() !== ""
            source: panel.artwork.thumbnail ?? ""
            fillMode: Image.PreserveAspectFit
            asynchronous: true
        }

        VButton {
            objectName: "songArtwork"
            Layout.fillWidth: true
            text: panel.session.artworkId === "" ? "Choose artwork…"
                : panel.artwork.id === undefined ? "Artwork missing: choose…" : "Change artwork…"
            iconName: "image"
            compact: true
            onClicked: artworkPicker.pick(panel.session.artworkId, id => panel.session.artworkId = id)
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
                    onClicked: panel.pickGroupBackground(groupRow.modelData)
                }
                VIconButton {
                    objectName: "removeGroup_" + groupRow.index
                    iconName: "x"
                    compact: true
                    tooltipText: "Remove the group"
                    onClicked: panel.removeGroup(groupRow.modelData.id, groupRow.modelData.label)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.xs
            VComboBox {
                id: arrangementChoice
                objectName: "arrangementChoice"
                Layout.fillWidth: true
                model: panel.session.arrangements
                textRole: "name"
                valueRole: "id"
                displayText: currentIndex < 0 ? "Groups in order" : currentText + (panel.session.arrangements[currentIndex].isDefault ? " (default)" : "")
                // Reads the list itself, because the id can change before the model does when a song opens.
                function resync() {
                    currentIndex = Qt.binding(() => panel.session.arrangements.findIndex(a => a.id === panel.session.arrangementId))
                }
                Component.onCompleted: resync()
                onModelChanged: resync()   // a new model moves the index
                onActivated: panel.session.arrangementId = currentValue
            }
            VButton { text: "New"; compact: true; onClicked: panel.session.addArrangement("Arrangement " + (panel.session.arrangements.length + 1)) }
            VButton {
                objectName: "defaultArrangementInEdit"
                text: "Default"
                compact: true
                enabled: arrangementChoice.currentIndex >= 0 && !panel.session.arrangements[arrangementChoice.currentIndex].isDefault
                onClicked: arrangementDefaultDialog.makeDefault(panel.session, panel.session.arrangements[arrangementChoice.currentIndex])
            }
            VButton {
                objectName: "deleteArrangementInEdit"
                text: "Del"
                compact: true
                enabled: arrangementChoice.currentIndex >= 0
                onClicked: {
                    const chosen = panel.session.arrangements[arrangementChoice.currentIndex]
                    arrangementDeleteDialog.ask(panel.session.songId, chosen.id, chosen.name, chosen.isDefault)
                }
            }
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
                    VIconButton {
                        objectName: "removeStep_" + step.index
                        iconName: "x"
                        compact: true
                        tooltipText: "Remove from the order"
                        onClicked: panel.removeStep(step.index, step.modelData.groupId, step.modelData.label)
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.xs
            VComboBox {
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

    // The panel has its own picker instead of the shell's, which backgroundPickRequested opens.
    // Artwork must be an image, and nothing else in the shell picks artwork.
    BackgroundPicker {
        id: artworkPicker
        objectName: "songArtworkPicker"
        title: "Choose Artwork"
        imagesOnly: true
    }
}
