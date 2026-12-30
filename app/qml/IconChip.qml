pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A small icon on a dark chip, for a mark over a picture.
Rectangle {
    id: chip

    property alias iconName: icon.name
    property alias iconSize: icon.size

    implicitWidth: 20
    implicitHeight: 16
    radius: Theme.radiusSm
    color: Theme.scrim
    border.width: 1
    border.color: Theme.borderDefault

    VIcon {
        id: icon
        anchors.centerIn: parent
        color: Theme.textPrimary
    }
}
