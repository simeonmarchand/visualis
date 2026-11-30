pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Consistent 34px pane section header with uppercase title and right-aligned action slot (spec §5).
Rectangle {
    id: root

    property string title: ""
    property string iconName: ""
    property bool showBottomBorder: true
    default property alias actions: actionsRow.data

    implicitHeight: 34
    implicitWidth: headerRow.implicitWidth + Theme.md * 2
    color: Theme.bgPanel

    RowLayout {
        id: headerRow
        anchors.fill: parent
        anchors.leftMargin: Theme.md
        anchors.rightMargin: Theme.sm
        spacing: Theme.xs + 2

        VIcon {
            visible: root.iconName !== ""
            name: root.iconName
            size: 14
            color: Theme.textTertiary
        }

        Text {
            text: root.title
            font: Theme.fontSection
            color: Theme.textSecondary
            elide: Text.ElideRight
            Layout.fillWidth: true
        }

        RowLayout {
            id: actionsRow
            spacing: Theme.xs
        }
    }

    Rectangle {
        visible: root.showBottomBorder
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.borderSubtle
    }
}
