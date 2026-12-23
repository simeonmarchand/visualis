import QtQuick
import Visualis.Ui

// One line that says whether the audience sees what's being edited (#578). It only informs, so clicks go
// through it. Each view gives it a place that's always free, so nothing moves when it comes or goes.
Rectangle {
    id: bar

    property string text: ""
    // True while the audience, or the stage, sees it. The dot is then orange, as LIVE is, and otherwise grey.
    property bool lit: false

    visible: text !== ""
    implicitWidth: label.x + label.implicitWidth + Theme.sm
    implicitHeight: 22
    radius: Theme.radiusSm
    color: Theme.bgWindow
    border.width: 1
    border.color: lit ? Theme.liveBorder : Theme.borderDefault

    Rectangle {
        id: dot
        x: Theme.sm
        anchors.verticalCenter: parent.verticalCenter
        width: 6
        height: 6
        radius: Theme.radiusPill
        color: bar.lit ? Theme.live : Theme.offScreen
    }

    Text {
        id: label
        objectName: "onScreenText"
        anchors.left: dot.right
        anchors.leftMargin: Theme.xs + 2
        anchors.right: parent.right
        anchors.rightMargin: Theme.sm
        anchors.verticalCenter: parent.verticalCenter
        text: bar.text
        font: Theme.fontCaption
        color: Theme.textPrimary
        elide: Text.ElideRight
    }
}
