import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// Shows what the live item's slide timer does next, and when (#377), with its pause button. It is at the
// bottom of the right rail with the stage strips, so when it shows or hides, the Clear buttons don't move
// under the mouse.
Rectangle {
    id: strip
    objectName: "slideTimerRow"

    visible: SlideTimer.active
    implicitHeight: row.implicitHeight + Theme.xs * 2
    color: Theme.bgSurface

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: Theme.borderSubtle
    }

    RowLayout {
        id: row
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Theme.md
        anchors.rightMargin: Theme.md
        spacing: Theme.xs

        VIconButton {
            objectName: "slideTimerPause"
            iconName: SlideTimer.paused ? "play" : "pause"
            tooltipText: SlideTimer.paused ? "Start the slide timer" : "Pause the slide timer"
            Accessible.name: tooltipText
            focusPolicy: Qt.NoFocus
            onClicked: Commands.run("play_pause_slides")
        }
        Text {
            objectName: "slideTimerName"
            Layout.fillWidth: true
            text: "Slide timer"
            font: Theme.fontCaption
            color: Theme.textSecondary
            elide: Text.ElideRight
        }
        Text {
            objectName: "slideTimerText"
            text: SlideTimer.text
            font: Theme.fontMonoCaption
            color: Theme.textPrimary
        }
    }
}
