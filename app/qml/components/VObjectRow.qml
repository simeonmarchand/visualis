import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A row in an editor's Objects list (#522): the box's icon and name, filled with the accent when
// chosen. Items in `trailing` go after the name, such as a button; with the name hidden they get
// its room.
Rectangle {
    id: row

    property string iconName: "type"
    property string text
    property bool chosen: false
    // Drawn fainter, as a box the stage doesn't draw.
    property bool dimmed: false
    property bool textVisible: true
    property alias trailing: slot.data

    implicitHeight: 30
    color: chosen ? Theme.accent : (hover.hovered ? Theme.bgSurfaceHover : "transparent")

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.sm + 2
        anchors.rightMargin: Theme.sm
        spacing: Theme.sm

        VIcon {
            name: row.iconName
            size: 14
            color: row.chosen ? Theme.textOnAccent : Theme.textSecondary
            opacity: row.dimmed ? 0.5 : 1
        }
        Label {
            Layout.fillWidth: true
            visible: row.textVisible
            text: row.text
            font: Theme.fontBody
            color: row.chosen ? Theme.textOnAccent : (row.dimmed ? Theme.textTertiary : Theme.textPrimary)
            elide: Text.ElideRight
        }
        RowLayout {
            id: slot
            Layout.fillWidth: !row.textVisible
            spacing: Theme.sm
        }
    }

    HoverHandler { id: hover }
}
