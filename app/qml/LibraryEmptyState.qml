pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The message an empty library grid shows (#97, #491). It says that nothing matches the
// filter, or it tells the operator how to fill the grid.
ColumnLayout {
    id: root

    property bool searching: false
    property string emptyText: ""
    property string noMatchText: ""

    spacing: Theme.xs + 2

    VIcon {
        Layout.alignment: Qt.AlignHCenter
        name: root.searching ? "search" : "image"
        size: 22
        color: Theme.textTertiary
    }

    Label {
        Layout.fillWidth: true
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.WordWrap
        font: Theme.fontCaption
        color: Theme.textSecondary
        text: root.searching ? root.noMatchText : root.emptyText
    }
}
