pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Asks for a name, and optionally some text: new and renamed services, headers, text items,
// and a reading's reference (#206).
VDialog {
    id: dialog
    iconName: "edit"

    property string placeholder: "Name"
    property bool withBody: false
    property string initialName: ""
    property string initialBody: ""
    property string nameLabel: withBody ? "Title" : "Name"
    // For a reading's reference: what reads it as it's typed, with the translation to show it in (#637). What it
    // reads as, or why it can't be read or shown, is under the field, and OK waits until it reads.
    property PassageQuery passage: null
    readonly property bool _ready: !passage || passage.ok
    readonly property string _message: {
        if (!passage)
            return ""
        if (!passage.ok)
            return passage.query === "" ? "" : passage.error
        return passage.problem !== "" ? passage.problem : passage.reference + " (" + passage.translation + ")"
    }
    Shortcut {
        sequence: "Ctrl+T"
        enabled: dialog.opened && dialog.passage !== null
        onActivated: dialog.passage.pickNext()
    }

    // Why the last OK failed. A handler of `chosen` sets it. The dialog then stays open and keeps the
    // typed text, as PasteSongDialog does.
    property string problem: ""

    signal chosen(string name, string body)

    onOpened: {
        if (problem !== "") {
            nameField.forceActiveFocus()
            return
        }
        nameField.text = initialName
        bodyArea.text = initialBody
        if (passage)
            passage.text = nameField.text   // also when the field had this text already
        nameField.selectAll()
        nameField.forceActiveFocus()
    }
    onAccepted: {
        problem = ""
        chosen(nameField.text, bodyArea.text)
    }
    onRejected: problem = ""
    // Runs after the dialog has finished closing, because opening it while it closes does nothing.
    onClosed: if (problem !== "") open()

    contentItem: ColumnLayout {
        spacing: Theme.md

        VCallout {
            objectName: "nameProblem"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            text: dialog.problem
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.xs + 2

            Label {
                text: dialog.nameLabel
                font: Theme.fontSection
                color: Theme.textTertiary
            }

            TextField {
                id: nameField
                objectName: "nameField"
                Layout.fillWidth: true
                implicitHeight: 34
                font: Theme.fontBody
                color: Theme.textPrimary
                placeholderTextColor: Theme.textTertiary
                selectionColor: Theme.accentMuted
                selectedTextColor: Theme.textPrimary
                selectByMouse: true
                verticalAlignment: TextInput.AlignVCenter
                leftPadding: Theme.md - 2
                rightPadding: Theme.md - 2
                placeholderText: dialog.placeholder
                KeyNavigation.tab: dialog.withBody ? bodyArea : null
                onAccepted: if (dialog._ready) dialog.accept()
                onTextChanged: if (dialog.passage) dialog.passage.text = text

                background: Rectangle {
                    radius: Theme.radiusSm
                    color: Theme.bgPanel
                    border.width: nameField.activeFocus ? 1.5 : 1
                    border.color: nameField.activeFocus
                                  ? Theme.accent
                                  : (nameField.hovered ? Theme.borderStrong : Theme.borderDefault)

                    Behavior on border.color {
                        ColorAnimation {
                            duration: Theme.durationFast
                            easing.type: Theme.easingType
                        }
                    }
                }
            }

            Label {
                objectName: "nameCheck"
                Layout.fillWidth: true
                visible: text !== ""
                text: dialog._message
                color: dialog._ready && dialog.passage?.problem === "" ? Theme.textSecondary : Theme.warning
                font: Theme.fontCaption
                wrapMode: Text.WordWrap
            }

            Loader {
                active: dialog.passage !== null
                visible: active
                Layout.fillWidth: true
                sourceComponent: TranslationChips { passage: dialog.passage }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: dialog.withBody
            visible: dialog.withBody
            spacing: Theme.xs + 2

            Label {
                text: "Slide Text"
                font: Theme.fontSection
                color: Theme.textTertiary
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 80
                Layout.preferredHeight: 132
                radius: Theme.radiusSm
                color: Theme.bgPanel
                border.width: bodyArea.activeFocus ? 1.5 : 1
                border.color: bodyArea.activeFocus
                              ? Theme.accent
                              : (bodyArea.hovered ? Theme.borderStrong : Theme.borderDefault)

                Behavior on border.color {
                    ColorAnimation {
                        duration: Theme.durationFast
                        easing.type: Theme.easingType
                    }
                }

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ScrollBar.vertical: VScrollBar {}

                    TextArea {
                        id: bodyArea
                        objectName: "bodyField"
                        font: Theme.fontBody
                        color: Theme.textPrimary
                        placeholderTextColor: Theme.textTertiary
                        selectionColor: Theme.accentMuted
                        selectedTextColor: Theme.textPrimary
                        selectByMouse: true
                        padding: Theme.md - 2
                        placeholderText: "Text (leave empty for a blank slide)"
                        wrapMode: TextArea.Wrap
                        background: Item {}
                    }
                }
            }
        }
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            onClicked: dialog.reject()
        }

        Item { Layout.fillWidth: true }

        VButton {
            objectName: "nameOk"
            text: "OK"
            variant: "primary"
            enabled: dialog._ready
            onClicked: dialog.accept()
        }
    }
}
