pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// The saved stage messages in the right rail (#373). Clicking a message shows it on the stage.
// StageMessageStrip shows which message is up and clears it.
StageList {
    id: root

    model: StageMessages
    itemName: "stageMessage"
    emptyText: "Save messages such as “Wrap up”, then click one to show it on the stage."
    layoutProblem: StageLayout.showsMessages ? ""
                 : "The stage layout “" + StageLayout.name + "” has no visible Message box, so messages don't show "
                   + "on the stage. Add one in Templates…, or choose another layout."
    dialogOpen: messageDialog.visible
    onEditRequested: id => messageDialog.openFor(id)
    onDeleteRequested: id => StageMessages.remove(id)

    function addMessage() {
        messageDialog.openFor("")
    }

    readonly property StageMessageDialog dialog: StageMessageDialog { id: messageDialog }

    delegate: StageRow {
        id: row
        required property string messageId
        required property int clearAfter
        // `text` is AbstractButton's own property. The model's role sets it.
        required text

        list: root
        itemId: messageId
        up: LiveState.stageMessage.messageId === messageId
        problem: StageStatus.messageProblem
        onClicked: Commands.run("show_stage_message", messageId)

        Text {
            Layout.fillWidth: true
            text: row.text
            textFormat: Text.PlainText
            font.pixelSize: Theme.fontSizeCaption
            font.weight: row.up ? Font.DemiBold : Font.Normal
            color: Theme.textPrimary
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
        }
        Text {
            visible: !row.up && row.clearAfter > 0
            text: StageMessages.timeText(row.clearAfter)
            font: Theme.fontCaption
            color: Theme.textTertiary
        }
    }
}
