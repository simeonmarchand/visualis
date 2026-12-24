pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Shows which file the background moves to by itself, and when (#574), so the operator knows about the
// change in advance. A still also has a pause button here, because only a video has the transport.
RowLayout {
    id: next
    objectName: "backgroundNext"
    spacing: Theme.xs + 2

    readonly property bool isStill: BackgroundSequence.timeText !== ""

    VIconButton {
        objectName: "backgroundNextPause"
        visible: next.isStill
        iconName: LiveState.backgroundPaused ? "play" : "pause"
        tooltipText: LiveState.backgroundPaused ? "Go on" : "Stay on this file"
        focusPolicy: Qt.NoFocus
        Layout.alignment: Qt.AlignVCenter
        onClicked: Commands.run("play_pause_background")
    }
    Label {
        objectName: "backgroundNextTitle"
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignVCenter
        // A video's own speaker button shows its mute, so this is for a still.
        text: (next.isStill && LiveState.backgroundRunMuted ? "Next (muted): " : "Next: ") + BackgroundSequence.nextTitle
        textFormat: Text.PlainText
        font: Theme.fontCaption
        color: Theme.textSecondary
        elide: Text.ElideRight
    }
    Label {
        objectName: "backgroundNextTime"
        visible: next.isStill
        text: (LiveState.backgroundPaused ? "paused, " : "in ") + BackgroundSequence.timeText
        font: Theme.fontMonoCaption
        color: Theme.textSecondary
        Layout.alignment: Qt.AlignVCenter
    }
}
