import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// A VDialog's footer. It draws a rule above a row of buttons, and its children go in the row.
Item {
    default property alias content: footerRow.data

    implicitHeight: footerRow.implicitHeight + Theme.lg * 2

    Rectangle {
        anchors {
            left: parent.left
            right: parent.right
            top: parent.top
            leftMargin: 1
            rightMargin: 1
        }
        height: 1
        color: Theme.borderSubtle
    }

    RowLayout {
        id: footerRow
        anchors {
            left: parent.left
            right: parent.right
            verticalCenter: parent.verticalCenter
            leftMargin: 20
            rightMargin: 20
        }
        spacing: Theme.sm
    }
}
