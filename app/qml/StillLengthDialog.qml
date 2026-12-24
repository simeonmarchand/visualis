pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Sets how long one still, or every still in a playlist, stays up before the next file (#574). If a save
// fails, the dialog stays open, keeps what the operator entered and says why.
VDialog {
    id: dialog
    objectName: "stillLengthDialog"
    title: "Stays Up"
    iconName: "clock"

    property list<string> stills: []   // asset ids
    property string subject: ""        // what the length is for, in words
    property int seconds: 0
    // Why a typed number was changed, or why the save failed. It is "" if neither happened.
    property string problem: ""
    onSecondsChanged: problem = ""

    // `files` are the stills as MediaLibrary.assets has them. The field starts from the length they
    // share, or from 10 seconds.
    function openFor(files: var, what: string) {
        stills = files.map(f => f.id)
        subject = what
        const shared = files.every(f => f.stillMs === files[0].stillMs) ? files[0].stillMs : 0
        seconds = shared > 0 ? Math.round(shared / 1000) : 10
        problem = ""
        open()
    }

    function reportTyped(typedProblem: string) {
        problem = typedProblem + " Check the numbers, then save."
    }

    function save() {
        // As in PlannedLengthDialog, a number still being typed takes effect here. If that changes the
        // number, the operator sees the change before it is saved.
        problem = ""
        saveButton.forceActiveFocus()
        if (problem !== "")
            return
        if (seconds === 0)
            problem = "Enter a length, or choose Until Replaced."
        else
            store(seconds)
    }

    // 0 is until something replaces them.
    function store(length: int) {
        if (MediaLibrary.setStillMs(stills, length * 1000))
            accept()
        else
            problem = MediaLibrary.report
    }

    contentItem: ColumnLayout {
        spacing: Theme.md

        VCallout {
            objectName: "stillLengthProblem"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            text: dialog.problem
        }

        Label {
            objectName: "stillLengthSubject"
            Layout.fillWidth: true
            text: dialog.subject
            textFormat: Text.PlainText
            color: Theme.textPrimary
            font: Theme.fontBody
            elide: Text.ElideRight
        }

        VLengthField {
            minutesName: "stillLengthMinutes"
            secondsName: "stillLengthSeconds"
            seconds: dialog.seconds
            onSecondsEdited: s => dialog.seconds = s
            onTypedTextChanged: problem => dialog.reportTyped(problem)
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Label {
                Layout.fillWidth: true
                text: "Then the next file in the playlist shows."
                color: Theme.textTertiary
                font: Theme.fontCaption
                wrapMode: Text.Wrap
            }
            VButton {
                objectName: "stillLengthNone"
                text: "Until Replaced"
                variant: "secondary"
                onClicked: dialog.store(0)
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
            objectName: "stillLengthSave"
            text: "Save"
            variant: "primary"
            // A press here must not take the number being typed. save() takes it, so save() sees
            // any change.
            focusPolicy: Qt.TabFocus
            onClicked: dialog.save()
        }
    }
}
