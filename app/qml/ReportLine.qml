import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// What the last action in a left-panel page did, with an × that closes it (#619). It hides when
// there's nothing to say. Items declared inside it, such as buttons, go between the text and the ×.
RowLayout {
    id: line
    // The label's objectName. The × appends "Close" to it for its own.
    property string name: ""
    property alias text: label.text
    property alias color: label.color
    property alias maximumLineCount: label.maximumLineCount
    // False while the text is progress, or a problem that closing it wouldn't end.
    property bool closable: true
    default property alias actions: actionRow.data
    signal closed()

    spacing: Theme.xs + 2
    visible: text !== ""

    Label {
        id: label
        objectName: line.name
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        elide: Text.ElideRight
        font: Theme.fontCaption
        color: Theme.textSecondary
    }
    RowLayout {
        id: actionRow
        Layout.alignment: Qt.AlignTop
        visible: children.length > 0
        spacing: line.spacing
    }
    VIconButton {
        objectName: line.name + "Close"
        Layout.alignment: Qt.AlignTop
        iconName: "x"
        iconSize: 14
        tooltipText: "Close this message"
        focusPolicy: Qt.NoFocus
        visible: line.closable
        onClicked: line.closed()
    }
}
