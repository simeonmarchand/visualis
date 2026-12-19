pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// What an empty library grid says (#97, #491): that nothing matches the filter, or what to do
// to fill it.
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
