pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Sets a service item's planned length (#562), in place of Planning Center's length. If a save
// fails, the dialog stays open, keeps what the operator entered and says why.
VDialog {
    id: dialog
    objectName: "plannedLengthDialog"
    title: "Planned Length"
    iconName: "clock"

    property string serviceId: ""
    // The item's ServiceList.items entry when the dialog opened.
    property var item: null
    readonly property bool imported: (item?.importedLength ?? "") !== ""
    // The length in effect when the dialog opened.
    readonly property int current: item?.plannedSeconds ?? 0
    property int seconds: 0
    // Why a typed number was changed, or why the save failed. It is "" if neither happened.
    property string problem: ""
    onSecondsChanged: problem = ""

    function openFor(service: string, entry: var) {
        serviceId = service
        item = entry
        seconds = current
        problem = ""
        open()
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
        if (seconds === 0 && imported)
            problem = "Enter a length, or use Planning Center's."
        else if (seconds === current)
            accept()   // so an unchanged length still follows Planning Center
        else
            store(seconds)
    }

    // 0 goes back to Planning Center's length, or to no length if Planning Center has none.
    function store(length: int) {
        if (ServiceList.setItemPlannedLength(serviceId, item.id, length))
            accept()
        else
            problem = ServiceList.report
    }

    contentItem: ColumnLayout {
        spacing: Theme.md

        VCallout {
            objectName: "plannedLengthProblem"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            text: dialog.problem
        }

        Label {
            Layout.fillWidth: true
            text: dialog.item?.title ?? ""
            color: Theme.textPrimary
            font: Theme.fontBody
            elide: Text.ElideRight
        }

        VLengthField {
            minutesName: "plannedLengthMinutes"
            secondsName: "plannedLengthSeconds"
            seconds: dialog.seconds
            onSecondsEdited: s => dialog.seconds = s
            onTypedTextChanged: problem => dialog.reportTyped(problem)
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Label {
                objectName: "plannedLengthImported"
                Layout.fillWidth: true
                text: dialog.imported ? "Planning Center: " + dialog.item.importedLength : ""
                color: Theme.textTertiary
                font: Theme.fontCaption
            }
            VButton {
                objectName: "plannedLengthReset"
                text: dialog.imported ? "Use Planning Center's" : "No planned length"
                variant: "secondary"
                enabled: (dialog.item?.ownPlannedSeconds ?? 0) > 0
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
            objectName: "plannedLengthSave"
            text: "Save"
            variant: "primary"
            // A press here must not take the number being typed. save() takes it, so save() sees
            // any change.
            focusPolicy: Qt.TabFocus
            onClicked: dialog.save()
        }
    }
}
