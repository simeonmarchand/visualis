import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// The two lines of a StageRow for a prop (#376) or a macro (#428). The first is its name, and the second is a note. A
// warning replaces the note and wraps, so the operator can read all of it.
ColumnLayout {
    id: root
    Layout.fillWidth: true
    spacing: 0

    required property string title
    property bool strong: false
    property string note: ""
    property string warning: ""
    property alias noteName: noteText.objectName

    Text {
        Layout.fillWidth: true
        text: root.title
        textFormat: Text.PlainText
        font.pixelSize: Theme.fontSizeCaption
        font.weight: root.strong ? Font.DemiBold : Font.Normal
        color: Theme.textPrimary
        elide: Text.ElideRight
    }
    Text {
        id: noteText
        Layout.fillWidth: true
        visible: text !== ""
        text: root.warning !== "" ? root.warning : root.note
        textFormat: Text.PlainText
        font: Theme.fontCaption
        color: root.warning !== "" ? Theme.warning : Theme.textTertiary
        wrapMode: root.warning !== "" ? Text.Wrap : Text.NoWrap
        elide: root.warning !== "" ? Text.ElideNone : Text.ElideRight
    }
}
