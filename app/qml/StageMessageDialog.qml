pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Adds a stage message (#373), or edits the one whose id openFor() gets. If a save fails, the dialog stays
// open with the typed text and says why.
VDialog {
    id: dialog
    objectName: "stageMessageDialog"
    title: messageId === "" ? "New Stage Message" : "Edit Stage Message"
    iconName: "edit-stage"

    property string messageId: ""
    property int clearAfter: 0

    // The clear times offered, plus the message's own when it isn't one of them.
    readonly property var times: {
        const seconds = [0, 10, 30, 60, 120, 300, 600]
        if (!seconds.includes(clearAfter))
            seconds.push(clearAfter)
        return seconds.sort((a, b) => a - b).map(s => ({
            seconds: s, name: s === 0 ? "When I clear it" : "After " + StageMessages.timeText(s)
        }))
    }

    function openFor(id: string) {
        const saved = StageMessages.fields(id)
        messageId = id
        clearAfter = saved.clearAfter ?? 0
        StageMessages.clearReport()
        messageField.text = saved.text ?? ""
        timeChoice.currentIndex = times.findIndex(t => t.seconds === clearAfter)
        open()
        messageField.selectAll()
        messageField.forceActiveFocus()
    }

    function save() {
        const seconds = times[timeChoice.currentIndex].seconds
        if (messageId === "" ? StageMessages.add(messageField.text, seconds)
                             : StageMessages.edit(messageId, messageField.text, seconds))
            accept()
    }

    // Replaces the selected text, or adds at the cursor.
    function insert(token: string) {
        messageField.remove(messageField.selectionStart, messageField.selectionEnd)
        messageField.insert(messageField.cursorPosition, token)
        messageField.forceActiveFocus()
    }

    onRejected: StageMessages.clearReport()

    contentItem: ColumnLayout {
        spacing: Theme.md

        VCallout {
            objectName: "stageMessageProblem"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            text: StageMessages.report
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            TextField {
                id: messageField
                objectName: "stageMessageField"
                Layout.fillWidth: true
                implicitHeight: 34
                font: Theme.fontBody
                color: Theme.textPrimary
                placeholderText: "Wrap up"
                placeholderTextColor: Theme.textTertiary
                selectionColor: Theme.accentMuted
                selectedTextColor: Theme.textPrimary
                selectByMouse: true
                maximumLength: StageMessages.maxLength
                leftPadding: Theme.md - 2
                rightPadding: Theme.md - 2
                onAccepted: if (saveButton.enabled) dialog.save()

                background: Rectangle {
                    radius: Theme.radiusSm
                    color: Theme.bgPanel
                    border.width: messageField.activeFocus ? 1.5 : 1
                    border.color: messageField.activeFocus ? Theme.accent
                                : messageField.hovered ? Theme.borderStrong : Theme.borderDefault
                }
            }

            VButton {
                id: clockButton
                objectName: "stageMessageInsertClock"
                text: "Clock"
                iconName: "clock"
                variant: "secondary"
                focusPolicy: Qt.NoFocus   // keep the cursor in the text
                onClicked: dialog.insert("{clock}")

                VTooltip {
                    visible: clockButton.hovered
                    text: "Insert {clock}, which shows the time on the stage"
                }
            }

            VButton {
                id: timerButton
                objectName: "stageMessageInsertTimer"
                text: "Timer"
                variant: "secondary"
                focusPolicy: Qt.NoFocus
                onClicked: dialog.insert("{timer}")

                VTooltip {
                    visible: timerButton.hovered
                    text: "Insert {timer}, which shows the stage timer that's running"
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Label {
                text: "Clears"
                color: Theme.textPrimary
                font: Theme.fontBody
            }

            VComboBox {
                id: timeChoice
                objectName: "stageMessageTime"
                Layout.fillWidth: true
                model: dialog.times
                textRole: "name"
                valueRole: "seconds"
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
            id: saveButton
            objectName: "stageMessageSave"
            text: "Save"
            variant: "primary"
            enabled: messageField.text.trim() !== ""
            onClicked: dialog.save()
        }
    }
}
