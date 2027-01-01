import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The separator line between groups of VMenuItems in a VMenu. The VMenu leaves it out when no item shows on
// one side of it.
MenuSeparator {
    property bool offered: true
    visible: offered
    height: offered ? implicitHeight : 0
    padding: 0
    topPadding: Theme.xs
    bottomPadding: Theme.xs
    contentItem: Rectangle {
        implicitWidth: 180
        implicitHeight: 1
        color: Theme.borderSubtle
    }
}
