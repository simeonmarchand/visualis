pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// The saved stage timers in the right rail (#372). Clicking a timer starts it on the stage and
// replaces any other. StageTimerStrip pauses, restarts and clears the timer that's up.
StageList {
    id: root

    model: StageTimers
    itemName: "stageTimer"
    emptyText: "Save timers such as “Sermon, 30:00”, then click one to start it on the stage."
    layoutProblem: StageStatus.timerHasBox ? ""
                 : "The stage layout “" + StageLayout.name + "” has no visible Timer box, so timers don't show "
                   + "on the stage. Add one in Templates…, or choose another layout."
    dialogOpen: timerDialog.visible
    onEditRequested: id => timerDialog.openFor(id)
    onDeleteRequested: id => StageTimers.remove(id)

    function addTimer() {
        timerDialog.openFor("")
    }

    readonly property StageTimerDialog dialog: StageTimerDialog { id: timerDialog }

    delegate: StageRow {
        id: row
        required property string timerId
        required property string name
        required property string timingText

        list: root
        itemId: timerId
        up: LiveState.stageTimer.timerId === timerId
        problem: StageStatus.timerProblem
        upText: LiveState.stageTimer.paused ? "Paused" : "On stage"
        upTone: LiveState.stageTimer.paused ? "neutral" : "next"
        text: name
        // Clicking the timer that's up does nothing, so a double-click can't restart it.
        onClicked: if (!up) Commands.run("start_stage_timer", timerId)

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0

            Text {
                Layout.fillWidth: true
                text: row.name
                textFormat: Text.PlainText
                font.pixelSize: Theme.fontSizeCaption
                font.weight: row.up ? Font.DemiBold : Font.Normal
                color: Theme.textPrimary
                elide: Text.ElideRight
            }
            StageTimerReading {
                objectName: "stageTimerReading" + row.index
                visible: row.up
            }
            Text {
                visible: !row.up
                text: row.timingText
                font: Theme.fontCaption
                color: Theme.textTertiary
            }
        }
    }
}
