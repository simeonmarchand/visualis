import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The separator line between groups of VMenuItems in a VMenu.
MenuSeparator {
    padding: 0
    topPadding: Theme.xs
    bottomPadding: Theme.xs
    contentItem: Rectangle {
        implicitWidth: 180
        implicitHeight: 1
        color: Theme.borderSubtle
    }
}
