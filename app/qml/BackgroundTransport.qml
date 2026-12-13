pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Plays, pauses, and scrubs the live background video (#361). The buttons don't take focus,
// like the rail's other controls, so the arrow keys and Space still control the slides.
RowLayout {
    id: transport
    objectName: "backgroundTransport"
    spacing: Theme.xs + 2

    required property BackgroundPlayer player

    VIconButton {
        objectName: "backgroundPlayPause"
        iconName: transport.player.paused ? "play" : "pause"
        tooltipText: transport.player.paused ? "Play" : "Pause"
        focusPolicy: Qt.NoFocus
        Layout.alignment: Qt.AlignVCenter
        onClicked: Commands.run("play_pause_background")
    }

    VSlider {
        id: scrubber
        objectName: "backgroundScrubber"
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignVCenter
        focusPolicy: Qt.NoFocus
        from: 0
        to: Math.max(1, transport.player.duration)
        // Seeks once, on release. Each seek is a decoder seek, which is expensive on a 4K file
        // during a service. During the drag, the handle tracks `position`, and `value` keeps the
        // video's position.
        live: false
        onPressedChanged: {
            if (!pressed)
                transport.player.seek(Math.round(valueAt(position)))
        }

        // Tracks the video's position, except while the operator drags the handle.
        Binding on value {
            when: !scrubber.pressed
            value: transport.player.position
            restoreMode: Binding.RestoreNone   // pressing keeps the position, not the slider's first 0
        }
    }

    Label {
        objectName: "backgroundTime"
        text: transport.player.timeText
        font: Theme.fontMonoCaption
        color: Theme.textSecondary
        Layout.alignment: Qt.AlignVCenter
    }
}
