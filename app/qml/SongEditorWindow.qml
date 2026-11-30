pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// Edit a song (#44, plan W3): title and credits, lyrics as text with "[Label]" headers and
// blank-line slide breaks, its groups, its arrangements, and its template, with a preview
// through that template. Click preview slides (Command or Shift for more) to override the
// template's style on just those (#95). The song and each group can have a default background
// (#99; a group's wins). Every change saves on its own.
Window {
    id: window
    objectName: "songEditorWindow"
    title: window.editor.loaded ? "Edit: " + window.editor.title : "Edit song"
    width: 1440
    height: 820
    minimumWidth: 960
    minimumHeight: 600
    color: "#1e1f22"
    transientParent: null

    // The operator window's song editing session, shared with its modes.
    required property SongEditor editor

    function edit(songId) {
        window.editor.songId = songId
        show()
        raise()
        requestActivate()
    }

    onClosing: commitPending()

    function commitPending() {
        applyPendingEdits()
        window.editor.flush()
    }

    // A title or credit still being typed, and lyrics waiting for the typing pause. Read
    // first: applying the title resets the credit fields to what the song has.
    function applyPendingEdits() {
        const t = titleField.text, c = ccli.text, a = authors.text, r = copyright.text
        window.editor.setTitle(t)
        window.editor.setCredits(c, a, r)
        applyPendingLyrics()
    }

    function applyPendingLyrics() {
        if (lyricsDirty.running) {
            lyricsDirty.stop()
            window.editor.applyLyrics(lyricsArea.text)
        }
    }

    Connections {
        target: window.editor
        function onLeavingSong() { window.applyPendingEdits() }
        function onEmptied() { window.close() }   // its song was deleted
        function onLyricsReset() {
            lyricsArea.text = window.editor.lyrics
            lyricsDirty.stop()
        }
    }

    // Typing saves after a short pause, not on every key.
    Timer {
        id: lyricsDirty
        interval: 600
        onTriggered: window.editor.applyLyrics(lyricsArea.text)
    }

    BackgroundPicker {
        id: backgroundPicker
        objectName: "songBackgroundPicker"
    }

    ColorDialog {
        id: colorDialog
        property string groupId
        onAccepted: window.editor.setGroupColor(groupId, selectedColor.toString())
    }

    Dialog {
        id: confirmDelete
        objectName: "confirmDelete"
        title: "Delete \"" + window.editor.title + "\"?"
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        standardButtons: Dialog.Yes | Dialog.Cancel
        Label { text: "The song and its arrangements are removed from the library. What's on screen now stays." }
        onAccepted: window.editor.deleteSong()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 10
        enabled: window.editor.loaded

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            TextField {
                id: titleField
                objectName: "songTitle"
                Layout.fillWidth: true
                font.pixelSize: 18
                placeholderText: "Title"
                text: window.editor.title
                onEditingFinished: window.editor.setTitle(text)
            }
            Label { text: "Template"; color: "#d0d3d8" }
            ComboBox {
                id: templateChoice
                objectName: "songTemplate"
                Layout.preferredWidth: 200
                model: TemplateLibrary.entries.filter(t => t.kind === "lyrics")
                textRole: "name"
                valueRole: "id"
                currentIndex: indexOfValue(window.editor.templateId)
                function resync() { currentIndex = Qt.binding(() => indexOfValue(window.editor.templateId)) }
                // indexOfValue doesn't re-run when the list changes around the chosen one; after
                // the new list is in, so the index is looked up in it.
                onModelChanged: Qt.callLater(resync)
                // A template deleted since: the song shows with the built-in (#93).
                displayText: currentIndex < 0 ? "Missing (built-in shows)" : currentText
                onActivated: window.editor.templateId = currentValue
            }
            Button {
                objectName: "songBackground"
                text: window.editor.backgroundId !== "" ? "Background ✓" : "Background…"
                onClicked: backgroundPicker.pick(window.editor.backgroundId, id => window.editor.backgroundId = id)
            }
            Button {
                text: "Delete song…"
                onClicked: confirmDelete.open()
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            TextField { id: ccli; placeholderText: "CCLI number (optional)"; text: window.editor.ccliNumber; Layout.preferredWidth: 180
                        onEditingFinished: window.editor.setCredits(ccli.text, authors.text, copyright.text) }
            TextField { id: authors; objectName: "songAuthors"; placeholderText: "Authors"; text: window.editor.authors; Layout.fillWidth: true
                        onEditingFinished: window.editor.setCredits(ccli.text, authors.text, copyright.text) }
            TextField { id: copyright; placeholderText: "Copyright"; text: window.editor.copyright; Layout.fillWidth: true
                        onEditingFinished: window.editor.setCredits(ccli.text, authors.text, copyright.text) }
        }

        Label {
            objectName: "editorProblems"
            Layout.fillWidth: true
            visible: text !== ""
            text: [window.editor.error].concat(window.editor.warnings).filter(s => s !== "").join("\n")
            wrapMode: Text.WordWrap
            color: "#e0b040"
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 16

            // Lyrics as text.
            ColumnLayout {
                Layout.preferredWidth: 420
                Layout.fillHeight: true
                Label { text: "Lyrics: [Verse 1] starts a group, a blank line starts a slide, (blank) is an empty slide"; color: "#8b8f96" }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    TextArea {
                        id: lyricsArea
                        objectName: "lyricsText"
                        font.family: "Menlo"
                        font.pixelSize: 13
                        wrapMode: TextArea.Wrap
                        onTextChanged: if (activeFocus) lyricsDirty.restart()
                        onActiveFocusChanged: if (!activeFocus) window.applyPendingLyrics()
                    }
                }
            }

            // Groups and the arrangement.
            ColumnLayout {
                Layout.preferredWidth: 360
                Layout.fillHeight: true
                spacing: 8

                Label { text: "Groups"; color: "#d0d3d8"; font.bold: true }
                ListView {
                    objectName: "groupList"
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(contentHeight, 260)
                    clip: true
                    model: window.editor.groups
                    spacing: 4
                    delegate: RowLayout {
                        id: groupRow
                        required property var modelData
                        width: ListView.view.width
                        spacing: 6
                        Rectangle {
                            Layout.preferredWidth: 22; Layout.preferredHeight: 22; radius: 3
                            color: groupRow.modelData.color !== "" ? groupRow.modelData.color : "#555b63"
                            border.color: "#8b8f96"
                            MouseArea {
                                anchors.fill: parent
                                onClicked: {
                                    colorDialog.groupId = groupRow.modelData.id
                                    colorDialog.selectedColor = parent.color
                                    colorDialog.open()
                                }
                            }
                        }
                        TextField {
                            Layout.fillWidth: true
                            text: groupRow.modelData.label
                            onEditingFinished: window.editor.renameGroup(groupRow.modelData.id, text)
                        }
                        Label {
                            text: groupRow.modelData.slideCount + (groupRow.modelData.slideCount === 1 ? " slide" : " slides")
                                  + (groupRow.modelData.arranged ? "" : " · not arranged")
                            color: groupRow.modelData.arranged ? "#8b8f96" : "#e0b040"
                        }
                        ToolButton {
                            text: "▣"
                            highlighted: groupRow.modelData.backgroundId !== ""
                            onClicked: {
                                const groupId = groupRow.modelData.id
                                backgroundPicker.pick(groupRow.modelData.backgroundId, id => window.editor.setGroupBackground(groupId, id))
                            }
                            ToolTip.visible: hovered
                            ToolTip.text: groupRow.modelData.backgroundId !== "" ? "Background (set)" : "Background…"
                        }
                        ToolButton { text: "✕"; onClicked: window.editor.removeGroup(groupRow.modelData.id) }
                    }
                }

                Label { text: "Arrangement"; color: "#d0d3d8"; font.bold: true; Layout.topMargin: 8 }
                RowLayout {
                    spacing: 6
                    ComboBox {
                        id: arrangementChoice
                        objectName: "arrangementChoice"
                        Layout.fillWidth: true
                        model: window.editor.arrangements
                        textRole: "name"
                        valueRole: "id"
                        displayText: currentIndex < 0 ? "Groups in order" : currentText + (window.editor.arrangements[currentIndex].isDefault ? " (default)" : "")
                        currentIndex: indexOfValue(window.editor.arrangementId)
                        onActivated: window.editor.arrangementId = currentValue
                    }
                    Button { text: "New"; onClicked: window.editor.addArrangement("Arrangement " + (window.editor.arrangements.length + 1)) }
                    Button {
                        text: "Default"
                        enabled: arrangementChoice.currentIndex >= 0 && !window.editor.arrangements[arrangementChoice.currentIndex].isDefault
                        onClicked: window.editor.makeDefaultArrangement(window.editor.arrangementId)
                    }
                    Button { text: "Delete"; enabled: arrangementChoice.currentIndex >= 0; onClicked: window.editor.removeArrangement(window.editor.arrangementId) }
                }
                TextField {
                    Layout.fillWidth: true
                    visible: arrangementChoice.currentIndex >= 0
                    placeholderText: "Arrangement name"
                    text: arrangementChoice.currentIndex >= 0 ? window.editor.arrangements[arrangementChoice.currentIndex].name : ""
                    onEditingFinished: window.editor.renameArrangement(window.editor.arrangementId, text)
                }

                // The play order, one row per step.
                ListView {
                    objectName: "sequenceList"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: window.editor.sequence
                    spacing: 3
                    delegate: Rectangle {
                        id: step
                        required property var modelData
                        required property int index
                        width: ListView.view.width
                        height: 30
                        radius: 3
                        color: step.modelData.color !== "" ? step.modelData.color : "#555b63"
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 8
                            Label { Layout.fillWidth: true; text: (step.index + 1) + ".  " + step.modelData.label; color: "white"; font.bold: true }
                            ToolButton { text: "▲"; enabled: step.index > 0; onClicked: window.editor.moveStep(step.index, -1) }
                            ToolButton { text: "▼"; enabled: step.index < window.editor.sequence.length - 1; onClicked: window.editor.moveStep(step.index, 1) }
                            ToolButton { text: "✕"; onClicked: window.editor.removeStep(step.index) }
                        }
                    }
                }
                RowLayout {
                    spacing: 6
                    ComboBox {
                        id: addChoice
                        Layout.fillWidth: true
                        model: window.editor.groups
                        textRole: "label"
                        valueRole: "id"
                    }
                    Button { text: "Add to order"; enabled: addChoice.currentIndex >= 0; onClicked: window.editor.addStep(addChoice.currentValue) }
                }
            }

            // Preview through the song's template, in play order.
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Label { text: "Preview (" + window.editor.previewSlides.length + " slides)"; color: "#d0d3d8"; font.bold: true }
                GridView {
                    id: preview
                    objectName: "editorPreview"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    model: window.editor.previewSlides
                    readonly property int columns: Math.max(1, Math.floor(width / 200))
                    cellWidth: Math.floor(width / columns)
                    cellHeight: Math.round((cellWidth - 10) * 9 / 16) + 34
                    ScrollBar.vertical: ScrollBar {}
                    delegate: SlideTile {
                        required property var modelData
                        required property int index
                        objectName: "previewTile" + index
                        width: preview.cellWidth - 10
                        content: modelData.content
                        groupLabel: modelData.groupLabel
                        groupColor: modelData.groupColor
                        isSelected: window.editor.selectedKeys.includes(modelData.key)
                        overrideCount: modelData.overrides
                        onClicked: modifiers => window.editor.selectSlide(modelData.key, (modifiers & (Qt.ControlModifier | Qt.MetaModifier | Qt.ShiftModifier)) !== 0)
                    }
                }
            }

            // The selected slides' style: what they override sticks, the rest follows the template.
            ColumnLayout {
                objectName: "slideStyle"
                visible: window.editor.selectedKeys.length > 0
                Layout.preferredWidth: 380
                Layout.fillHeight: true
                spacing: 8
                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: window.editor.selectedKeys.length === 1 ? "This slide's style" : window.editor.selectedKeys.length + " slides' style"
                        color: "#d0d3d8"
                        font.bold: true
                    }
                    Button {
                        objectName: "resetSlides"
                        text: "Reset all"
                        enabled: window.editor.overriddenProperties.length > 0 || window.editor.slideTransitionOverridden
                        onClicked: window.editor.resetSlides()
                    }
                    Button { text: "Done"; onClicked: window.editor.clearSelection() }
                }
                Label {
                    Layout.fillWidth: true
                    text: "Changes here apply to the selected slides only. Highlighted fields override the template; ↺ puts one back."
                    wrapMode: Text.WordWrap
                    color: "#8b8f96"
                }
                ScrollView {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    ColumnLayout {
                        width: parent.width
                        spacing: 8
                        TransitionControls {
                            objectName: "slideTransition"
                            label: "Transition"
                            maxMs: window.editor.maxTransitionMs
                            transition: window.editor.slideTransition
                            overridden: window.editor.slideTransitionOverridden
                            mixed: window.editor.slideTransitionMixed
                            onEdited: change => window.editor.setSlideTransition(change)
                            onResetRequested: window.editor.resetSlideTransition()
                        }
                        RegionStyleControls {
                            Layout.fillWidth: true
                            style: window.editor.slideStyle
                            regions: window.editor.regions
                            regionId: window.editor.regionId
                            overridden: window.editor.overriddenProperties
                            mixed: window.editor.mixedProperties
                            onRegionChosen: id => window.editor.regionId = id
                            onEdited: (path, value) => window.editor.setSlideProperty(path, value)
                            onResetRequested: path => window.editor.resetSlideProperty(path)
                        }
                    }
                }
            }
        }
    }
}
