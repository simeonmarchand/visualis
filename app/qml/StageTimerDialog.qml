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
    // Says that a typed number was changed, or "".
    property string numberProblem: ""
    onSecondsChanged: numberProblem = ""
    onMinuteOfDayChanged: numberProblem = ""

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
        numberProblem = ""
        StageTimers.clearReport()
        nameField.text = saved.name ?? ""
        open()
        nameField.selectAll()
        nameField.forceActiveFocus()
    }

    function reportTyped(typed: string) {
        numberProblem = (typed === "" ? "A number was left empty." : "“" + typed + "” can't be used there.")
                        + " Check the numbers, then save."
    }

    function save() {
        // A number still being typed takes effect when its field loses focus. If that changes it, the
        // operator sees the number that would be saved before it is.
        numberProblem = ""
        saveButton.forceActiveFocus()
        if (numberProblem !== "")
            return
        if (timerId === "" ? StageTimers.add(nameField.text, kind, seconds, minuteOfDay)
                           : StageTimers.edit(timerId, nameField.text, kind, seconds, minuteOfDay))
            accept()
    }

    onRejected: StageTimers.clearReport()

    contentItem: ColumnLayout {
        id: form
        spacing: Theme.md

        // Takes a number still being typed before a click on another control acts. A choice made from
        // the keyboard keeps its focus.
        function finishTyping() {
            if (Window.activeFocusItem instanceof TextInput)
                nameField.forceActiveFocus()
        }

        VCallout {
            objectName: "stageTimerProblem"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            text: dialog.numberProblem !== "" ? dialog.numberProblem : StageTimers.report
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
            onActivated: index => {
                form.finishTyping()
                dialog.numberProblem = ""   // about a number this kind doesn't use
                dialog.kind = dialog.kinds[index].value
            }
        }

        RowLayout {
            visible: dialog.kind === "countdown"
            spacing: Theme.sm

            VStepper {
                objectName: "stageTimerMinutes"
                from: 0
                to: 24 * 60
                typedTo: 99999   // more than a day is refused with a reason, not cut to a day
                suffix: " min"
                value: Math.floor(dialog.seconds / 60)
                onValueEdited: v => dialog.seconds = v * 60 + dialog.seconds % 60
                onTypedTextChanged: typed => dialog.reportTyped(typed)
            }
            VStepper {
                objectName: "stageTimerSeconds"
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
            id: timeOfDay
            visible: dialog.kind === "until"
            spacing: Theme.sm

            readonly property int hour: Math.floor(dialog.minuteOfDay / 60)
            readonly property bool afternoon: hour >= 12
            // Only the hour's place in its half of the day counts, so 14 is 2 and 12 comes first.
            function setTime(hour: int, minute: int, pm: bool) {
                dialog.minuteOfDay = (hour % 12 + (pm ? 12 : 0)) * 60 + minute
            }

            VStepper {
                objectName: "stageTimerHour"
                from: 1
                to: 12
                // Typed on a 24-hour clock, 0 is midnight and 14 is 2 PM.
                typedFrom: 0
                typedTo: 23
                value: timeOfDay.hour % 12 === 0 ? 12 : timeOfDay.hour % 12
                onValueEdited: v => timeOfDay.setTime(v, dialog.minuteOfDay % 60, v > 12 || (v > 0 && timeOfDay.afternoon))
                onTypedTextChanged: typed => dialog.reportTyped(typed)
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
                onValueEdited: v => timeOfDay.setTime(timeOfDay.hour, v, timeOfDay.afternoon)
                onTypedTextChanged: typed => dialog.reportTyped(typed)
            }
            VSegmentedControl {
                objectName: "stageTimerAmPm"
                model: [{text: "AM", objectName: "stageTimerAm"}, {text: "PM", objectName: "stageTimerPm"}]
                currentIndex: timeOfDay.afternoon ? 1 : 0
                onActivated: index => {
                    form.finishTyping()   // so this choice wins over an hour typed as 14
                    const problem = dialog.numberProblem   // a new time would clear it
                    timeOfDay.setTime(timeOfDay.hour, dialog.minuteOfDay % 60, index === 1)
                    dialog.numberProblem = problem
                }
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
            // A press here must not take the number being typed. save() does, so it sees any change.
            focusPolicy: Qt.TabFocus
            onClicked: dialog.save()
        }
    }
}
