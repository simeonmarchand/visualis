import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// The stage timer that's up (#372), with its controls, at the bottom of the right rail. Like
// StageMessageStrip, it's always visible. It still shows a timer that was deleted from the list while
// it was up. The strip is short, because both strips can show in the smallest window.
Rectangle {
    id: strip
    objectName: "stageTimerStrip"

    readonly property bool reaches: StageStatus.timerProblem === ""
    required property VIconButton addButton   // the Stage Timers card's + (#572)

    visible: LiveState.stageTimer.timerId !== ""
    implicitHeight: column.implicitHeight + Theme.xs * 2
    color: reaches ? Theme.nextMuted : Theme.warningMuted

    VMenu {
        id: stripMenu
        objectName: "stageTimerStripMenu"

        ButtonItem { objectName: "stageTimerStripNew"; button: strip.addButton; label: strip.addButton.tooltipText + "…" }
        VMenuSeparator {}
        ButtonItem {
            objectName: "stageTimerStripPause"
            button: pauseButton
            about: LiveState.stageTimer.timerId
            label: LiveState.stageTimer.paused ? "Resume" : "Pause"
            toolTip: enabled ? "" : pauseButton.tooltipText
        }
        ButtonItem {
            objectName: "stageTimerStripRestart"
            button: restartButton
            about: LiveState.stageTimer.timerId
            label: "Restart"
            toolTip: enabled ? "" : restartButton.tooltipText
        }
        ButtonItem {
            objectName: "stageTimerStripClear"
            button: clearButton
            about: LiveState.stageTimer.timerId
            label: "Clear Timer"
        }
    }
    MenuTarget {
        anchors.fill: parent
        key: "stageTimerStrip"
        menuFor: () => stripMenu
    }

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Theme.md
        anchors.rightMargin: Theme.md
        spacing: 0

        Text {
            objectName: "stageTimerStripStatus"
            Layout.fillWidth: true
            text: (strip.reaches ? "Timer on stage" : "Not on stage: " + StageStatus.timerProblem)
                  + (LiveState.stageTimer.paused ? ", paused" : "")
            font: Theme.fontCaption
            color: strip.reaches ? Theme.next : Theme.warning
            elide: Text.ElideRight
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.xs

            StageTimerReading {
                objectName: "stageTimerStripReading"
            }
            Text {
                objectName: "stageTimerStripName"
                Layout.fillWidth: true
                text: LiveState.stageTimer.name
                textFormat: Text.PlainText
                font: Theme.fontBody
                color: Theme.textPrimary
                elide: Text.ElideRight
            }

            VIconButton {
                id: pauseButton
                objectName: "pauseStageTimer"
                iconName: LiveState.stageTimer.paused ? "play" : "pause"
                tooltipText: !LiveState.stageTimer.canPause ? "A timer that counts to a time of day can't pause"
                           : LiveState.stageTimer.paused ? "Resume" : "Pause"
                enabled: LiveState.stageTimer.canPause
                focusPolicy: Qt.NoFocus
                onClicked: Commands.run("pause_stage_timer")
            }
            VIconButton {
                id: restartButton
                objectName: "restartStageTimer"
                iconName: "rotate-ccw"
                tooltipText: LiveState.stageTimer.canPause ? "Restart" : "A timer that counts to a time of day can't restart"
                enabled: LiveState.stageTimer.canPause
                focusPolicy: Qt.NoFocus
                onClicked: Commands.run("restart_stage_timer")
            }
            VIconButton {
                id: clearButton
                objectName: "clearStageTimer"
                iconName: "x"
                tooltipText: "Clear the timer from the stage"
                focusPolicy: Qt.NoFocus
                onClicked: Commands.run("clear_stage_timer")
            }
        }
    }
}
