pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Play or pause and scrub the live background video (#361). The buttons keep focus off
// themselves, as the rail's other controls do, so the arrow keys and Space stay with the slides.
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
        // Seeks once, on release: each seek is a decoder seek, on a 4K file during a service.
        // The handle follows the drag meanwhile (position), and value stays the video's.
        live: false
        onPressedChanged: {
            if (!pressed)
                transport.player.seek(Math.round(valueAt(position)))
        }

        // Follows the video, except while the operator drags it.
        Binding on value {
            when: !scrubber.pressed
            value: transport.player.position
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
