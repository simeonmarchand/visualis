pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Draws a list's markers beside its text (#600), in the look of its words. Each of `markers` has a `text`, its
// left edge `x` and its `baseline`, such as a placedMarker.
Item {
    id: list

    property var markers: []
    property regionStyle textStyle
    property string fontFamily: textStyle.fontFamily
    property int pixelSize: 1
    property bool outlined: textStyle.outline.width > 0

    Repeater {
        model: list.markers
        delegate: Text {
            required property var modelData
            objectName: "listMarker"
            x: modelData.x
            y: modelData.baseline - baselineOffset
            text: modelData.text
            textFormat: Text.PlainText
            font.family: list.fontFamily
            font.pixelSize: list.pixelSize
            font.weight: list.textStyle.weight
            font.italic: list.textStyle.italic
            color: list.textStyle.color
            style: list.outlined ? Text.Outline : Text.Normal
            styleColor: list.textStyle.outline.color
        }
    }
}
