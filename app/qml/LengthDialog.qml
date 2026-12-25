pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Sets one length in minutes and seconds. PlannedLengthDialog, StillLengthDialog, SlideTimerDialog and
// SlideTimeDialog use it. If a save fails, the dialog stays open, keeps what the operator entered and shows the reason.
VDialog {
    id: dialog
    iconName: "clock"

    property string namePrefix: ""     // starts the object name of each control
    property string subject: ""        // what the length is for
    property int current: -1           // the length in effect, which Save leaves as it is; -1 for none
    property string zeroProblem: ""    // why 0 can't be saved, or "" when it can
    property string note: ""
    property string noteName: ""       // the note's object name
    property string resetText: ""      // the button that goes back to no length of its own
    property bool resetEnabled: true
    // Controls for another setting that is saved with the length, and whether the operator changed it.
    property alias extraControls: extraColumn.data
    property bool extraEdited: false

    property int seconds: 0
    // Why a typed number was changed, or why the save failed. It is "" if neither happened.
    property string problem: ""
    onSecondsChanged: problem = ""

    // Save the length, or 0 for the reset button, then call stored().
    signal storeRequested(int length)

    function openWith(length: int) {
        seconds = length
        problem = ""
        open()
    }

    function stored(ok: bool, why: string) {
        if (ok)
            accept()
        else
            problem = why
    }

    function reportTyped(typedProblem: string) {
        problem = typedProblem + " Check the numbers, then save."
    }

    function save() {
        // As in StageTimerDialog, a number still being typed takes effect here. If that changes the
        // number, the operator sees the change before it is saved.
        problem = ""
        saveButton.forceActiveFocus()
        if (problem !== "")
            return
        if (seconds === 0 && zeroProblem !== "")
            problem = zeroProblem
        else if (seconds === current && !extraEdited)
            accept()
        else
            storeRequested(seconds)
    }

    contentItem: ColumnLayout {
        spacing: Theme.md

        VCallout {
            objectName: dialog.namePrefix + "Problem"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            text: dialog.problem
        }

        Label {
            objectName: dialog.namePrefix + "Subject"
            Layout.fillWidth: true
            text: dialog.subject
            textFormat: Text.PlainText
            color: Theme.textPrimary
            font: Theme.fontBody
            elide: Text.ElideRight
        }

        VLengthField {
            minutesName: dialog.namePrefix + "Minutes"
            secondsName: dialog.namePrefix + "Seconds"
            seconds: dialog.seconds
            onSecondsEdited: s => dialog.seconds = s
            onTypedTextChanged: problem => dialog.reportTyped(problem)
        }

        ColumnLayout {
            id: extraColumn
            Layout.fillWidth: true
            visible: children.length > 0
            spacing: Theme.xs + 2
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Label {
                objectName: dialog.noteName
                Layout.fillWidth: true
                text: dialog.note
                color: Theme.textTertiary
                font: Theme.fontCaption
                wrapMode: Text.Wrap
            }
            VButton {
                objectName: dialog.namePrefix + "Reset"
                text: dialog.resetText
                variant: "secondary"
                enabled: dialog.resetEnabled
                onClicked: dialog.storeRequested(0)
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
            objectName: dialog.namePrefix + "Save"
            text: "Save"
            variant: "primary"
            // A press here must not commit the number being typed. save() commits it, so save() sees
            // any change.
            focusPolicy: Qt.TabFocus
            onClicked: dialog.save()
        }
    }
}
