pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The Reading tab of Edit's inspector (Phase 4 spec section 6, #206): what a reading has
// beyond its slides. Its reference, read as it's typed with errors shown here, the translation
// it shows and where each translation's text comes from, and the layout. SlideEditorShell
// shows it as the document panel; EditView supplies it.
ColumnLayout {
    id: panel
    objectName: "passageDocumentPanel"
    spacing: Theme.sm

    required property PassageEditor session

    // The reference as typed, read again at each key: never blocks the editor.
    readonly property var check: BibleLibrary.checkReference(referenceField.text)

    property bool _referenceTyped: false

    // Saves a reference typed but not yet applied. One that can't be read isn't saved:
    // ServiceList's report says so, and so does the line under the field.
    function applyPendingFields() {
        if (!_referenceTyped)
            return
        _referenceTyped = false
        referencePause.stop()
        panel.session.setReference(referenceField.text)
    }

    component SectionLabel: Label {
        font: Theme.fontSection
        color: Theme.textSecondary
    }

    Connections {
        target: panel.session
        function onFieldsReset() {
            panel._referenceTyped = false
            referencePause.stop()
            referenceField.text = panel.session.reference
        }
        function onLeavingDocument() { panel.applyPendingFields() }
    }
    Component.onCompleted: referenceField.text = panel.session.reference

    // A reference saves after a typing pause once it reads; until then the error shows, and
    // leaving the field or the reading reports it wasn't saved.
    Timer {
        id: referencePause
        interval: 600
        onTriggered: {
            if (panel.check.ok)
                panel.applyPendingFields()
        }
    }

    SectionLabel { text: "Reference" }

    TextField {
        id: referenceField
        objectName: "passageReference"
        Layout.fillWidth: true
        placeholderText: "e.g. Romans 8:28-39"
        selectByMouse: true
        onTextEdited: {
            panel._referenceTyped = true
            referencePause.restart()
        }
        onEditingFinished: panel.applyPendingFields()
    }

    Label {
        objectName: "passageReferenceCheck"
        Layout.fillWidth: true
        // The display form when it reads; the reason when it doesn't, saying it isn't saved.
        text: panel.check.ok ? panel.check.reference
              : referenceField.text === panel.session.reference ? panel.check.error
              : panel.check.error + " Not saved."
        color: panel.check.ok ? Theme.textSecondary : Theme.cued
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }

    SectionLabel {
        text: "Translation"
        Layout.topMargin: Theme.sm
    }

    Label {
        Layout.fillWidth: true
        visible: !panel.session.ownTranslations
        text: "Follows the church's default translation."
        color: Theme.textTertiary
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }

    Repeater {
        model: panel.session.translations
        delegate: RowLayout {
            id: translationRow
            required property var modelData
            Layout.fillWidth: true
            spacing: Theme.xs

            CheckBox {
                objectName: "passageTranslation_" + translationRow.modelData.abbrev
                text: translationRow.modelData.abbrev
                checked: translationRow.modelData.chosen
                focusPolicy: Qt.NoFocus
                ToolTip.visible: hovered
                ToolTip.text: translationRow.modelData.name
                onClicked: {
                    panel.session.chooseTranslation(translationRow.modelData.abbrev, checked)
                    checked = Qt.binding(() => translationRow.modelData.chosen)   // what was saved
                }
            }
            Label {
                objectName: "passageTranslationStatus_" + translationRow.modelData.abbrev
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignRight
                text: translationRow.modelData.status
                color: translationRow.modelData.shown ? Theme.textSecondary : Theme.textTertiary
                font: Theme.fontCaption
                elide: Text.ElideRight
            }
        }
    }

    SectionLabel {
        text: "Layout"
        Layout.topMargin: Theme.sm
    }

    // Single only for now: side by side and alternating are stored, but show a translation
    // at a time until they render (#209).
    Repeater {
        model: [
            { value: "single", text: "Single", ready: true },
            { value: "side_by_side", text: "Side by side", ready: false },
            { value: "alternating", text: "Alternating", ready: false }
        ]
        delegate: RadioButton {
            id: layoutChoice
            required property var modelData
            objectName: "passageLayout_" + modelData.value
            text: modelData.ready ? modelData.text : modelData.text + " (not yet)"
            checked: panel.session.layout === modelData.value
            enabled: modelData.ready
            focusPolicy: Qt.NoFocus
            onClicked: {
                panel.session.setLayout(modelData.value)
                checked = Qt.binding(() => panel.session.layout === layoutChoice.modelData.value)
            }
        }
    }

    Label {
        objectName: "passageWarnings"
        Layout.fillWidth: true
        Layout.topMargin: Theme.sm
        visible: text !== ""
        text: panel.session.warnings.join("\n")
        color: Theme.cued
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }

    Label {
        Layout.fillWidth: true
        Layout.topMargin: Theme.sm
        text: "The slides come from the Bible. Move their breaks in Reflow; style them with the reading's template."
        color: Theme.textTertiary
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }
}
