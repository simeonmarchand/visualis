import QtQuick
import Visualis.Ui

// The current text of the stage timer that's up (#372), as the stage shows it. Empty when none is up.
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
        running: reading.visible && LiveState.stageTimer.counting
        onTriggered: reading.now = new Date()
    }
}
