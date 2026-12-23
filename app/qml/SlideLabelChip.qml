pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A slide's label (#405) on its tile or row, with the name and color from SlideLabels. It is hidden for
// a slide without a label. If the chip is too narrow for text, it shows only the color.
Rectangle {
    id: chip

    // {id, name} as the slide stores it, or {} for none.
    property var slideLabel: ({})
    readonly property var shown: SlideLabels.revision >= 0 ? SlideLabels.shown(slideLabel) : ({})
    readonly property string name: shown.name ?? ""
    readonly property string labelColor: shown.color ?? ""

    visible: name !== ""
    // This is a whole number, because a layout rounds down and would cut the name's last letter.
    implicitWidth: Math.ceil(nameText.implicitWidth) + (Theme.xs + 1) * 2
    implicitHeight: 18
    radius: Theme.radiusSm
    color: labelColor !== "" ? labelColor : Theme.bgSurfacePressed
    // The border keeps a dark color visible on the dark tile.
    border.width: 1
    border.color: Theme.borderStrong

    Text {
        id: nameText
        objectName: "slideLabelName"
        anchors.fill: parent
        anchors.leftMargin: Theme.xs + 1
        anchors.rightMargin: Theme.xs + 1
        visible: chip.width >= 24
        text: chip.name
        textFormat: Text.PlainText
        font: Theme.fontCaption
        color: chip.labelColor !== "" ? Theme.textOn(chip.color) : Theme.textPrimary
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
}
