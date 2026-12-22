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
    // Reads the name as it's typed: (text) => {ok, message}. The message shows under the field
    // (what it reads as, or why it can't be read), and OK waits until it's ok.
    property var check: null
    readonly property var checked: check ? check(nameField.text) : ({ ok: true, message: "" })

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
                onAccepted: if (dialog.checked.ok) dialog.accept()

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
                visible: dialog.check !== null && text !== ""
                text: dialog.checked.message
                color: dialog.checked.ok ? Theme.textSecondary : Theme.warning
                font: Theme.fontCaption
                wrapMode: Text.WordWrap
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
            enabled: dialog.checked.ok
            onClicked: dialog.accept()
        }
    }
}
