import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// The stage message that's up (#373), with its Clear button, at the bottom of the right rail. It's
// outside the rail's scrolling part, so it's always visible. It also shows a message that was
// deleted from the list while it was up.
Rectangle {
    id: strip
    objectName: "stageMessageStrip"

    readonly property bool reaches: StageStatus.messageProblem === ""
    property int secondsLeft: 0
    required property VIconButton addButton   // the Stage Messages card's + (#572)

    visible: LiveState.stageMessage.text !== ""
    implicitHeight: row.implicitHeight + Theme.sm * 2
    color: reaches ? Theme.nextMuted : Theme.warningMuted

    function updateLeft() {
        secondsLeft = LiveState.stageMessage.secondsLeft()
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

    VMenu {
        id: stripMenu
        objectName: "stageMessageStripMenu"

        ButtonItem { objectName: "stageMessageStripNew"; button: strip.addButton; label: strip.addButton.tooltipText + "…" }
        VMenuSeparator {}
        ButtonItem {
            objectName: "stageMessageStripClear"
            button: clearButton
            about: LiveState.stageMessage.messageId
            label: "Clear Message"
        }
    }
    MenuTarget {
        anchors.fill: parent
        key: "stageMessageStrip"
        menuFor: () => stripMenu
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
                text: (strip.reaches ? "Message on stage" : "Not on stage: " + StageStatus.messageProblem)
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
            id: clearButton
            objectName: "clearStageMessage"
            text: "Clear"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            onClicked: Commands.run("clear_stage_message")
        }
    }
}
