import QtQuick
import Visualis.Ui

// What the stage timer that's up reads now (#372), as the stage shows it. Empty when there is none.
Text {
    id: reading

    property date now: new Date()

    text: LiveState.stageTimer.live.text(now)
    textFormat: Text.PlainText
    font: Theme.fontMono
    color: Theme.textPrimary

    Connections {
        target: LiveState.stageTimer
        function onChanged() { reading.now = new Date() }
    }
    Timer {
        interval: 100
        repeat: true
        triggeredOnStart: true
        running: reading.visible && LiveState.stageTimer.timerId !== ""
        onTriggered: reading.now = new Date()
    }
}
