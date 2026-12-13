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
        onClicked: transport.player.setPaused(!transport.player.paused)
    }

    VSlider {
        id: scrubber
        objectName: "backgroundScrubber"
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignVCenter
        focusPolicy: Qt.NoFocus
        from: 0
        to: Math.max(1, transport.player.duration)
        onMoved: transport.player.seek(Math.round(value))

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
