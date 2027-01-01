import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// This is a list row with a right-click menu over all of it (#573). Items declared in a MenuRow go in a RowLayout. The
// MenuTarget can't go in the RowLayout, because the layout would place it beside the other items.
Item {
    id: root

    // This is the same as in MenuTarget.
    required property string key
    required property var menuFor
    default property alias content: columns.data
    // The outline goes around the row, because the row's text can start at its very edge. What clips the row must leave
    // room for that, or the row sets this to 0.
    property real markInset: -Theme.xs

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
        markInset: root.markInset
    }
}
