pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Sets how long a service item is planned to run (#562), in place of Planning Center's length. If a
// save fails, the dialog stays open with what the operator entered and says why.
VDialog {
    id: dialog
    objectName: "plannedLengthDialog"
    title: "Planned Length"
    iconName: "clock"

    property string serviceId: ""
    // The item's ServiceList.items entry when the dialog opened.
    property var item: null
    readonly property bool imported: (item?.importedSeconds ?? 0) > 0
    // The length in effect when the dialog opened.
    readonly property int current: item?.plannedSeconds || item?.importedSeconds || 0
    property int seconds: 0
    // Why a typed number was changed, or why the save failed. "" for neither.
    property string problem: ""
    onSecondsChanged: problem = ""

    function openFor(service: string, entry: var) {
        serviceId = service
        item = entry
        seconds = current
        problem = ""
        open()
    }

    function reportTyped(typed: string) {
        problem = (typed === "" ? "A number was left empty." : "“" + typed + "” can't be used there.")
                  + " Check the numbers, then save."
    }

    function save() {
        // As in StageTimerDialog: a number still being typed takes effect here, and if that changes it,
        // the operator sees it before it's saved.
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

    // 0 goes back to Planning Center's length, or to none.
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

        RowLayout {
            spacing: Theme.sm

            VStepper {
                objectName: "plannedLengthMinutes"
                from: 0
                to: 24 * 60
                typedTo: 99999   // more than a day is refused with a reason, not cut to a day
                suffix: " min"
                value: Math.floor(dialog.seconds / 60)
                onValueEdited: v => dialog.seconds = v * 60 + dialog.seconds % 60
                onTypedTextChanged: typed => dialog.reportTyped(typed)
            }
            VStepper {
                objectName: "plannedLengthSeconds"
                from: 0
                to: 59
                typedTo: 24 * 60 * 60   // 90 is 1 min 30 s
                suffix: " s"
                value: dialog.seconds % 60
                onValueEdited: v => dialog.seconds = Math.floor(dialog.seconds / 60) * 60 + v
                onTypedTextChanged: typed => dialog.reportTyped(typed)
            }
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
                enabled: (dialog.item?.plannedSeconds ?? 0) > 0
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
            // A press here must not take the number being typed. save() does, so it sees any change.
            focusPolicy: Qt.TabFocus
            onClicked: dialog.save()
        }
    }
}
