pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The saved stage messages in the right rail (#373). Clicking a message shows it on the stage. Its
// menu edits, moves and deletes it. StageMessageStrip shows which message is up and clears it.
// Nothing here takes the keyboard focus, so the live keys keep working after a click.
ColumnLayout {
    id: root
    spacing: Theme.xs

    function addMessage() {
        messageDialog.openFor("", "", 0)
    }

    QtObject {
        readonly property StageMessageDialog dialog: StageMessageDialog { id: messageDialog }

        // Acts by id on the message it opened for, because the rows can change while it's open.
        readonly property VMenu menu: VMenu {
            id: messageMenu
            objectName: "stageMessageMenu"
            property string messageId: ""
            property string messageText: ""
            property int clearAfter: 0
            property int row: 0

            VMenuItem {
                objectName: "stageMessageEdit"
                text: "Edit…"
                onTriggered: messageDialog.openFor(messageMenu.messageId, messageMenu.messageText, messageMenu.clearAfter)
            }
            VMenuItem {
                objectName: "stageMessageUp"
                text: "Move Up"
                enabled: messageMenu.row > 0
                onTriggered: StageMessages.move(messageMenu.messageId, -1)
            }
            VMenuItem {
                objectName: "stageMessageDown"
                text: "Move Down"
                enabled: messageMenu.row < StageMessages.count - 1
                onTriggered: StageMessages.move(messageMenu.messageId, 1)
            }
            VMenuSeparator {}
            VMenuItem {
                objectName: "stageMessageDelete"
                text: "Delete"
                onTriggered: StageMessages.remove(messageMenu.messageId)
            }
        }
    }

    Label {
        objectName: "stageMessagesEmpty"
        Layout.fillWidth: true
        visible: StageMessages.count === 0
        text: "Save messages such as “Wrap up”, then click one to show it on the stage."
        color: Theme.textTertiary
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }

    // This shows before a message is up, so the operator finds out before the sermon.
    Label {
        objectName: "stageMessagesNoBox"
        Layout.fillWidth: true
        visible: StageMessages.count > 0 && !StageLayout.showsMessages
        text: "The stage layout “" + StageLayout.name + "” has no visible Message box, so messages don't show "
              + "on the stage. Add one in Templates…, or choose another layout."
        color: Theme.warning
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }

    Repeater {
        model: StageMessages

        delegate: AbstractButton {
            id: row
            required property int index
            required property string messageId
            required property int clearAfter
            // `text` is AbstractButton's own property. The model's role sets it.
            required text
            readonly property bool up: LiveState.stageMessage.messageId === messageId

            objectName: "stageMessage" + index
            Layout.fillWidth: true
            implicitHeight: Math.max(32, contentItem.implicitHeight + topPadding + bottomPadding)
            leftPadding: Theme.sm + 2
            rightPadding: Theme.xs
            topPadding: Theme.xs
            bottomPadding: Theme.xs
            hoverEnabled: true
            focusPolicy: Qt.NoFocus
            onClicked: Commands.run("show_stage_message", messageId)

            function openMenu(at: Item) {
                messageMenu.messageId = messageId
                messageMenu.messageText = text
                messageMenu.clearAfter = clearAfter
                messageMenu.row = index
                messageMenu.popup(at)
            }

            contentItem: RowLayout {
                spacing: Theme.xs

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

                VBadge {
                    objectName: "stageMessageUp" + row.index
                    visible: row.up
                    text: StageMessageStatus.problem === "" ? "On stage" : "Not showing"
                    tone: StageMessageStatus.problem === "" ? "next" : "warning"
                    showDot: true
                }

                Text {
                    visible: !row.up && row.clearAfter > 0
                    text: StageMessages.timeText(row.clearAfter)
                    font: Theme.fontCaption
                    color: Theme.textTertiary
                }

                VIconButton {
                    objectName: "stageMessageMore" + row.index
                    iconName: "more-horizontal"
                    tooltipText: "Edit, move or delete"
                    focusPolicy: Qt.NoFocus
                    onClicked: row.openMenu(this)
                }
            }

            background: Rectangle {
                radius: Theme.radiusSm
                color: row.up ? Theme.nextMuted
                     : row.down ? Theme.bgSurfacePressed : row.hovered ? Theme.bgSurfaceHover : Theme.bgPanel
                border.width: 1
                border.color: row.up ? Theme.next : row.hovered ? Theme.borderStrong : Theme.borderSubtle
            }

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: row.openMenu(row)
            }
        }
    }

    // Why a move or a delete wasn't saved. The dialog shows its own errors.
    Label {
        objectName: "stageMessagesReport"
        Layout.fillWidth: true
        visible: text !== "" && !messageDialog.visible
        text: StageMessages.report
        color: Theme.warning
        font: Theme.fontCaption
        wrapMode: Text.WordWrap
    }
}
