pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A panel that opens above the inspector's footer (#554). It holds Slide Notes in Edit mode and the
// sample text in Theme mode. Its owner opens it, and its own button closes it.
Rectangle {
    id: drawer

    property bool expanded: false
    property string title: ""
    property bool titleItalic: false
    property string closeTooltip: "Close"
    default property alias content: contentSlot.data
    // Items that go between the title and the close button.
    property alias actions: actionsRow.data

    Layout.fillWidth: true
    Layout.preferredHeight: 132
    visible: expanded
    color: Theme.bgWindow

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: 1
        color: Theme.borderSubtle
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: 1
        anchors.leftMargin: Theme.md
        anchors.rightMargin: Theme.sm
        anchors.bottomMargin: Theme.sm
        spacing: Theme.xs

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: Theme.xs
            spacing: Theme.xs

            Label {
                text: drawer.title
                font.family: Theme.fontSection.family
                font.pixelSize: Theme.fontSection.pixelSize
                font.weight: Theme.fontSection.weight
                font.italic: drawer.titleItalic
                color: Theme.textSecondary
                Layout.fillWidth: true
            }

            RowLayout {
                id: actionsRow
                spacing: Theme.xs
            }

            VIconButton {
                iconName: "x"
                compact: true
                focusPolicy: Qt.NoFocus
                tooltipText: drawer.closeTooltip
                onClicked: drawer.expanded = false
            }
        }

        Item {
            id: contentSlot
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
