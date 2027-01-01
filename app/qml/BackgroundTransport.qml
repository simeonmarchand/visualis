pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Plays, pauses, and scrubs the live background video (#361). Sets the video to loop or play once
// (#495), and mutes it or sets its volume (#506). Like the rail's other controls, the buttons don't
// take focus, so the arrow keys and Space still control the slides.
ColumnLayout {
    id: transport
    objectName: "backgroundTransport"
    spacing: Theme.xs

    required property BackgroundPlayer player
    // The card's right-click menu uses this (#572).
    readonly property alias playButton: play
    readonly property alias muteButton: mute
    readonly property alias loopButton: loop
    // The asset of the background on screen. It is read again whenever the library's assets change.
    readonly property var asset: MediaLibrary.revision >= 0 ? MediaLibrary.asset(player.showingId) : ({})

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.xs + 2

        VIconButton {
            id: play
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

        // Lit while the video loops. The end action belongs to the asset, so the media library saves
        // it. When a change can't be saved, the tooltip shows the reason, since the operator is
        // looking at the button. The reason stays until the next click or until another background
        // goes live.
        VIconButton {
            id: loop
            objectName: "backgroundLoop"
            readonly property bool goesOn: transport.asset.atEnd === "next"   // through its playlist (#574)
            readonly property bool playsOnce: transport.asset.atEnd === "hold" || goesOn
            property string failure: ""
            property string failedFor: ""
            iconName: "repeat"
            active: !playsOnce
            tooltipText: failedFor !== "" && failedFor === transport.player.showingId
                         ? failure : goesOn ? "Goes on to the next file: click to loop"
                         : playsOnce ? "Plays once: click to loop" : "Loops: click to play once"
            focusPolicy: Qt.NoFocus
            Layout.alignment: Qt.AlignVCenter
            onClicked: {
                const id = transport.player.showingId
                const saved = MediaLibrary.setAtEnd(id, playsOnce ? "loop" : "hold")
                failedFor = saved ? "" : id
                failure = saved ? "" : MediaLibrary.report
            }
        }
    }

    // A looping video starts muted and one that plays once starts heard. Muting belongs to the layer,
    // like pausing, and lasts while the video stays on screen. One volume setting covers every video.
    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.xs + 2

        VIconButton {
            id: mute
            objectName: "backgroundMute"
            // mute_background does nothing until the layer's next background is on screen.
            enabled: LiveState.backgroundId === transport.player.showingId
            iconName: transport.player.muted ? "volume-off" : "volume"
            active: !transport.player.muted
            tooltipText: transport.player.muted ? "Muted: click to hear it" : "Sound on: click to mute"
            focusPolicy: Qt.NoFocus
            Layout.alignment: Qt.AlignVCenter
            onClicked: Commands.run("mute_background")
        }

        VSlider {
            id: volume
            objectName: "backgroundVolume"
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            focusPolicy: Qt.NoFocus
            from: 0
            to: 1
            onMoved: transport.player.volume = value

            Binding on value {
                when: !volume.pressed
                value: transport.player.volume
                restoreMode: Binding.RestoreNone
            }
        }
    }
}
