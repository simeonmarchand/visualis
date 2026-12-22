pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The saved stage timers in the right rail (#372). Clicking a timer starts it on the stage, in place
// of any other. Its menu edits, moves and deletes it. StageTimerStrip pauses, restarts and clears the
// one that's up. Nothing here takes the keyboard focus, so the live keys keep working after a click.
ColumnLayout {
    id: root
    spacing: Theme.xs

    function addTimer() {
        timerDialog.openFor("", "", "countdown", 300, -1)
    }

    QtObject {
        readonly property StageTimerDialog dialog: StageTimerDialog { id: timerDialog }

        // Acts by id on the timer it opened for, because the rows can change while it's open.
        readonly property VMenu menu: VMenu {
            id: timerMenu
            objectName: "stageTimerMenu"
            property string timerId: ""
            property string timerName: ""
            property string kind: ""
            property int seconds: 0
            property int minuteOfDay: -1
            property int row: 0

            VMenuItem {
                objectName: "stageTimerEdit"
                text: "Edit…"
                onTriggered: timerDialog.openFor(timerMenu.timerId, timerMenu.timerName, timerMenu.kind,
                                                 timerMenu.seconds, timerMenu.minuteOfDay)
            }
            VMenuItem {
                objectName: "stageTimerUp"
                text: "Move Up"
                enabled: timerMenu.row > 0
                onTriggered: StageTimers.move(timerMenu.timerId, -1)
            }
            VMenuItem {
                objectName: "stageTimerDown"
                text: "Move Down"
                enabled: timerMenu.row < StageTimers.count - 1
                onTriggered: StageTimers.move(timerMenu.timerId, 1)
            }
            VMenuSeparator {}
            VMenuItem {
                objectName: "stageTimerDelete"
                text: "Delete"
                onTriggered: StageTimers.remove(timerMenu.timerId)
            }
        }
    }

    Label {
        objectName: "stageTimersEmpty"
        Layout.fillWidth: true
        visible: StageTimers.count === 0
        text: "Save timers such as “Sermon, 30:00”, then click one to start it on the stage."
        color: Theme.textTertiary
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }

    // This shows before a timer starts, so the operator finds out before the sermon.
    Label {
        objectName: "stageTimersNoBox"
        Layout.fillWidth: true
        visible: StageTimers.count > 0 && !StageLayout.showsTimers
        text: "The stage layout “" + StageLayout.name + "” has no visible Timer box, so timers don't show "
              + "on the stage. Add one in Templates…, or choose another layout."
        color: Theme.warning
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }

    Repeater {
        model: StageTimers

        delegate: AbstractButton {
            id: row
            required property int index
            required property string timerId
            required property string name
            required property string kind
            required property int seconds
            required property int minuteOfDay
            required property string timingText
            readonly property bool up: LiveState.stageTimer.timerId === timerId

            objectName: "stageTimer" + index
            Layout.fillWidth: true
            implicitHeight: contentItem.implicitHeight + topPadding + bottomPadding
            leftPadding: Theme.sm + 2
            rightPadding: Theme.xs
            topPadding: Theme.xs
            bottomPadding: Theme.xs
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            text: name
            // The timer that's up keeps going, so a double-click can't restart it.
            onClicked: if (!up) Commands.run("start_stage_timer", timerId)

            function openMenu(at: Item) {
                timerMenu.timerId = timerId
                timerMenu.timerName = name
                timerMenu.kind = kind
                timerMenu.seconds = seconds
                timerMenu.minuteOfDay = minuteOfDay
                timerMenu.row = index
                timerMenu.popup(at)
            }

            contentItem: RowLayout {
                spacing: Theme.xs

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
                        objectName: "stageTimerTiming" + row.index
                        visible: !row.up
                        text: row.timingText
                        font: Theme.fontCaption
                        color: Theme.textTertiary
                    }
                }

                VBadge {
                    objectName: "stageTimerUp" + row.index
                    readonly property bool reaches: StageStatus.timerProblem === ""
                    visible: row.up
                    text: !reaches ? "Not showing" : LiveState.stageTimer.paused ? "Paused" : "On stage"
                    tone: !reaches ? "warning" : LiveState.stageTimer.paused ? "neutral" : "next"
                    showDot: true
                }

                VIconButton {
                    objectName: "stageTimerMore" + row.index
                    iconName: "more-horizontal"
                    tooltipText: "Edit, move or delete"
                    focusPolicy: Qt.NoFocus
                    onClicked: row.openMenu(this)
                }
            }

            background: Rectangle {
                radius: Theme.radiusSm
                color: row.up ? Theme.nextMuted
                     : row.down ? Theme.bgSurfacePressed : row.hovered ? Theme.bgSurfaceHover : Theme.bgPanel
                border.width: 1
                border.color: row.up ? Theme.next : row.hovered ? Theme.borderStrong : Theme.borderSubtle
            }

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: row.openMenu(row)
            }
        }
    }

    // Why a move or a delete wasn't saved. The dialog shows its own errors.
    Label {
        objectName: "stageTimersReport"
        Layout.fillWidth: true
        visible: text !== "" && !timerDialog.visible
        text: StageTimers.report
        color: Theme.warning
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }
}
