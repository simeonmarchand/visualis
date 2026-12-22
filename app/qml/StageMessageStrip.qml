import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// The stage message that's up (#373), with its Clear button, at the bottom of the right rail. It's
// outside the rail's scrolling part, so it always shows, and it also shows a message that was
// deleted from the list while it was up.
Rectangle {
    id: strip
    objectName: "stageMessageStrip"

    readonly property bool stageOff: OutputController.turnedOff.includes("stage")
    readonly property bool reaches: StageLayout.showsMessages && !stageOff
    property int secondsLeft: 0

    visible: LiveState.stageMessage.text !== ""
    implicitHeight: row.implicitHeight + Theme.sm * 2
    color: reaches ? Theme.nextMuted : Theme.warningMuted

    function updateLeft() {
        const at = LiveState.stageMessage.clearsAt.getTime()
        secondsLeft = isNaN(at) ? 0 : Math.max(0, Math.ceil((at - Date.now()) / 1000))
    }
    Component.onCompleted: updateLeft()

    Connections {
        target: LiveState.stageMessage
        function onChanged() { strip.updateLeft() }
    }
    Timer {
        interval: 250
        repeat: true
        running: strip.visible && strip.secondsLeft > 0
        onTriggered: strip.updateLeft()
    }

    RowLayout {
        id: row
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Theme.md
        anchors.rightMargin: Theme.md
        spacing: Theme.sm

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0

            Text {
                objectName: "stageMessageStripStatus"
                Layout.fillWidth: true
                text: (!StageLayout.showsMessages ? "Not on stage: no Message box"
                       : strip.stageOff ? "Not on stage: the stage output is off" : "Message on stage")
                      + (strip.secondsLeft > 0 ? ", clears in " + strip.secondsLeft + " s" : "")
                font: Theme.fontCaption
                color: strip.reaches ? Theme.next : Theme.warning
                elide: Text.ElideRight
            }
            Text {
                objectName: "stageMessageStripText"
                Layout.fillWidth: true
                text: LiveState.stageMessage.text
                textFormat: Text.PlainText
                font: Theme.fontBody
                color: Theme.textPrimary
                elide: Text.ElideRight
            }
        }

        VButton {
            objectName: "clearStageMessage"
            text: "Clear"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            onClicked: Commands.run("clear_stage_message")
        }
    }
}
