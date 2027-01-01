import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// A row of a list with a right-click menu over all of it (#573). What's declared in a MenuRow goes in a RowLayout. The
// MenuTarget can't go in there too, because the layout would give it a place beside the rest.
Item {
    id: root

    // As in MenuTarget.
    required property string key
    required property var menuFor
    default property alias content: columns.data

    implicitHeight: columns.implicitHeight

    RowLayout {
        id: columns
        anchors.fill: parent
        spacing: Theme.sm
    }
    MenuTarget {
        anchors.fill: parent
        key: root.key
        menuFor: root.menuFor
    }
}
