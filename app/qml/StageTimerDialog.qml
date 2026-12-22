pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Adds a stage timer (#372), or edits the one whose id openFor() gets. If a save fails, the dialog
// stays open with what the operator entered and says why.
VDialog {
    id: dialog
    objectName: "stageTimerDialog"
    title: timerId === "" ? "New Stage Timer" : "Edit Stage Timer"
    iconName: "clock"

    property string timerId: ""
    property string kind: "countdown"
    // A countdown's length.
    property int seconds: 0
    // An "until" timer's time, in minutes from midnight.
    property int minuteOfDay: 0

    readonly property var kinds: [
        {value: "countdown", text: "Count down", objectName: "stageTimerCountdown"},
        {value: "until", text: "Until a time", objectName: "stageTimerUntil"},
        {value: "count_up", text: "Count up", objectName: "stageTimerCountUp"}
    ]

    function openFor(id: string) {
        const saved = StageTimers.fields(id)
        const minute = saved.minuteOfDay ?? -1
        timerId = id
        kind = saved.kind ?? "countdown"
        seconds = saved.seconds ?? 300
        minuteOfDay = minute >= 0 ? minute : 10 * 60
        StageTimers.clearReport()
        nameField.text = saved.name ?? ""
        open()
        nameField.selectAll()
        nameField.forceActiveFocus()
    }

    function save() {
        saveButton.forceActiveFocus()   // a number still being typed takes effect when its field loses focus
        if (timerId === "" ? StageTimers.add(nameField.text, kind, seconds, minuteOfDay)
                           : StageTimers.edit(timerId, nameField.text, kind, seconds, minuteOfDay))
            accept()
    }

    onRejected: StageTimers.clearReport()

    contentItem: ColumnLayout {
        spacing: Theme.md

        VCallout {
            objectName: "stageTimerProblem"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            text: StageTimers.report
        }

        TextField {
            id: nameField
            objectName: "stageTimerField"
            Layout.fillWidth: true
            implicitHeight: 34
            font: Theme.fontBody
            color: Theme.textPrimary
            placeholderText: "Sermon"
            placeholderTextColor: Theme.textTertiary
            selectionColor: Theme.accentMuted
            selectedTextColor: Theme.textPrimary
            selectByMouse: true
            maximumLength: StageTimers.maxNameLength
            leftPadding: Theme.md - 2
            rightPadding: Theme.md - 2
            onAccepted: if (saveButton.enabled) dialog.save()

            background: Rectangle {
                radius: Theme.radiusSm
                color: Theme.bgPanel
                border.width: nameField.activeFocus ? 1.5 : 1
                border.color: nameField.activeFocus ? Theme.accent
                            : nameField.hovered ? Theme.borderStrong : Theme.borderDefault
            }
        }

        VSegmentedControl {
            objectName: "stageTimerKind"
            Layout.fillWidth: true
            model: dialog.kinds
            currentIndex: dialog.kinds.findIndex(k => k.value === dialog.kind)
            onActivated: index => dialog.kind = dialog.kinds[index].value
        }

        RowLayout {
            visible: dialog.kind === "countdown"
            spacing: Theme.sm

            VStepper {
                objectName: "stageTimerMinutes"
                from: 0
                to: 24 * 60
                suffix: " min"
                value: Math.floor(dialog.seconds / 60)
                onValueEdited: v => dialog.seconds = v * 60 + dialog.seconds % 60
            }
            VStepper {
                objectName: "stageTimerSeconds"
                from: 0
                to: 59
                suffix: " s"
                value: dialog.seconds % 60
                onValueEdited: v => dialog.seconds = Math.floor(dialog.seconds / 60) * 60 + v
            }
        }

        RowLayout {
            id: timeOfDay
            visible: dialog.kind === "until"
            spacing: Theme.sm

            readonly property int hour: Math.floor(dialog.minuteOfDay / 60)
            readonly property bool afternoon: hour >= 12
            // `hour12` is 1 to 12, where 12 comes first.
            function setTime(hour12: int, minute: int, pm: bool) {
                dialog.minuteOfDay = (hour12 % 12 + (pm ? 12 : 0)) * 60 + minute
            }

            VStepper {
                objectName: "stageTimerHour"
                from: 1
                to: 12
                value: timeOfDay.hour % 12 === 0 ? 12 : timeOfDay.hour % 12
                onValueEdited: v => timeOfDay.setTime(v, dialog.minuteOfDay % 60, timeOfDay.afternoon)
            }
            Label {
                text: ":"
                color: Theme.textPrimary
                font: Theme.fontBody
            }
            VStepper {
                objectName: "stageTimerMinute"
                from: 0
                to: 59
                minimumDigits: 2
                value: dialog.minuteOfDay % 60
                onValueEdited: v => timeOfDay.setTime(timeOfDay.hour % 12, v, timeOfDay.afternoon)
            }
            VSegmentedControl {
                objectName: "stageTimerAmPm"
                model: ["AM", "PM"]
                currentIndex: timeOfDay.afternoon ? 1 : 0
                onActivated: index => timeOfDay.setTime(timeOfDay.hour % 12, dialog.minuteOfDay % 60, index === 1)
            }
        }

        Label {
            visible: dialog.kind === "count_up"
            Layout.fillWidth: true
            text: "Counts up from 0:00 when you start it."
            color: Theme.textTertiary
            font: Theme.fontCaption
            wrapMode: Text.WordWrap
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
            objectName: "stageTimerSave"
            text: "Save"
            variant: "primary"
            enabled: nameField.text.trim() !== ""
            onClicked: dialog.save()
        }
    }
}
