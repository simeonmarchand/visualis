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
    // The stored reference changed (another program, a re-import) while this one was typed.
    property bool _changedElsewhere: false
    // The reading the field was filled from, so a reset for another reading isn't taken for a
    // change to this one.
    property string _shownItemId: ""
    // The reading's service and title. The message about an unsaved reference uses them.
    property string _shownServiceId: ""
    property string _shownTitle: ""
    readonly property bool _unsaved: referenceField.text.trim() !== panel.session.reference.trim()
    // On screen now: a save would change what the audience sees, so only Return saves it.
    readonly property bool _live: panel.session.itemId !== "" && LiveState.itemId === panel.session.itemId

    // The shell's call before a slide click or an edit: saves a reference typed but not yet
    // applied, unless the reading is live, where only Return changes what the audience sees
    // and the typing stays in the field.
    function applyPendingFields() {
        if (!_live)
            commitReference()
    }

    // Leaving the reading (another mode, item or reading, or quitting): saves the typing as
    // applyPendingFields does. If the reading is live or the save fails, a message quotes what was
    // typed and the field shows the stored reference again, so the typing can't be saved later
    // unannounced.
    function leaveReference() {
        if (!_referenceTyped)
            return
        if (!_unsaved) {   // typed, then put back as stored: nothing to save or report
            showStoredReference()
            return
        }
        applyPendingFields()
        if (_referenceTyped) {
            reportUnsaved()
            showStoredReference()
        }
    }

    // Saves the typed reference, live or not (Return). One that can't be read, or that a busy
    // library refused, isn't saved: ServiceList's report says so, the line under the field
    // says "Not saved", and leaving the reading tries again.
    function commitReference() {
        if (!_referenceTyped)
            return
        _referenceTyped = false
        if (panel.session.setReference(referenceField.text))
            _changedElsewhere = false
        else
            _referenceTyped = true
    }

    // The paste dialog for `abbrev`, on the text the reading keeps for it. A reference typed
    // but not applied is saved first (unless the reading is live), so the paste is checked
    // against the reference the slides use.
    function openPaste(abbrev: string) {
        applyPendingFields()
        pasteDialog.translation = abbrev
        pasteDialog.initialText = panel.session.pastedText(abbrev)
        pasteDialog.initialFor = panel.session.pastedFor(abbrev)
        pasteDialog.open()
    }

    // An emptied field has nothing to quote, and its message would replace one that does.
    function reportUnsaved() {
        if (referenceField.text.trim() !== "")
            ServiceList.reportUnsavedReference(_shownServiceId, _shownItemId, _shownTitle, referenceField.text)
    }

    function showStoredReference() {
        _referenceTyped = false
        _changedElsewhere = false
        _shownItemId = panel.session.itemId
        _shownServiceId = ServiceList.openId
        _shownTitle = panel.session.title
        referenceField.text = panel.session.reference
    }

    component SectionLabel: Label {
        font: Theme.fontSection
        color: Theme.textSecondary
    }

    Connections {
        target: panel.session
        function onFieldsReset() {
            const sameReading = panel.session.itemId === panel._shownItemId
            if (panel._referenceTyped && sameReading && panel._unsaved) {
                // What was typed stays, marked, rather than vanish under the stored reference.
                if (panel.session.loaded) {
                    panel._changedElsewhere = true
                    return
                }
                panel.reportUnsaved()
            }
            panel.showStoredReference()
        }
        function onTitleChanged() {
            if (panel.session.loaded && panel.session.itemId === panel._shownItemId)
                panel._shownTitle = panel.session.title
        }
        function onLeavingDocument() { panel.leaveReference() }
    }
    Component.onCompleted: showStoredReference()

    SectionLabel { text: "Reference" }

    TextField {
        id: referenceField
        objectName: "passageReference"
        Layout.fillWidth: true
        placeholderText: "e.g. Romans 8:28-39"
        selectByMouse: true
        onTextEdited: panel._referenceTyped = true
        // Saved on Return; on leaving the field or the reading while it isn't live; never at a
        // typing pause, since a save changes a live reading on screen.
        onAccepted: panel.commitReference()
        FieldFocus.onActiveChanged: {
            if (FieldFocus.active) {
                _cancelled = false   // only an Esc on the way out cancels
                return
            }
            if (_cancelled)
                panel.showStoredReference()
            else
                panel.applyPendingFields()   // which leaves a live reading's typing alone
            _cancelled = false
        }
        // Esc backs out of what was typed: Main's Esc shortcut leaves the field, and leaving
        // puts the stored reference back instead of saving.
        property bool _cancelled: false
        Keys.onShortcutOverride: event => {
            _cancelled = event.key === Qt.Key_Escape
            event.accepted = false   // a Keys handler accepts by default; the shortcut must still run
        }
    }

    Label {
        objectName: "passageReferenceCheck"
        Layout.fillWidth: true
        // The display form when it reads; the reason when it doesn't; "Not saved" until the
        // field matches the stored reference.
        text: panel._unsaved && panel._changedElsewhere ? "Not saved: the reference was changed elsewhere."
              : !panel._unsaved ? (panel.check.ok ? panel.check.reference : panel.check.error)
              : (panel.check.ok ? panel.check.reference + ". " : panel.check.error + " ")
                + (panel._live && panel.check.ok ? "Not saved: press Return to show it." : "Not saved.")
        color: panel.check.ok && !panel._unsaved ? Theme.textSecondary : Theme.warning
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
        delegate: ColumnLayout {
            id: translationRow
            required property var modelData
            Layout.fillWidth: true
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.xs

                VCheckBox {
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

            // A translation the app can't look up: its text is pasted for this reading (#207).
            RowLayout {
                visible: translationRow.modelData.pastable
                Layout.fillWidth: true
                spacing: Theme.xs

                VButton {
                    objectName: "passagePaste_" + translationRow.modelData.abbrev
                    text: translationRow.modelData.pastedForOther ? "Paste text again…"
                        : translationRow.modelData.pasted ? "Edit pasted text…" : "Paste text…"
                    iconName: "file-text"
                    compact: true
                    onClicked: panel.openPaste(translationRow.modelData.abbrev)
                }
                VButton {
                    objectName: "passagePasteRemove_" + translationRow.modelData.abbrev
                    visible: translationRow.modelData.pasted
                    text: "Remove"
                    variant: "ghost"
                    compact: true
                    onClicked: panel.session.setPastedText(translationRow.modelData.abbrev, "")
                }
            }
        }
    }

    PastePassageDialog {
        id: pasteDialog
        objectName: "passagePasteDialog"
        // Bound, so a reference changed while it's open (a re-import) is the one checked.
        reference: panel.session.reference
        // Refused (a busy library, a cap): the dialog stays open with the paste and says why.
        onPasted: text => {
            if (panel.session.setPastedText(pasteDialog.translation, text))
                pasteDialog.close()
            else
                pasteDialog.problem = ServiceList.report
        }
    }

    SectionLabel {
        text: "Layout"
        Layout.topMargin: Theme.sm
    }

    Repeater {
        model: [
            { value: "single", text: "Single" },
            { value: "side_by_side", text: "Side by side" },
            { value: "alternating", text: "Alternating" }
        ]
        delegate: VRadioButton {
            id: layoutChoice
            required property var modelData
            objectName: "passageLayout_" + modelData.value
            text: modelData.text
            checked: panel.session.layout === modelData.value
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
        color: Theme.warning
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
