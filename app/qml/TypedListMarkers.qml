import QtQuick
import Visualis.Ui

// Draws a list's markers beside `editor` while its text is typed on the canvas (#600). They aren't in the text, so they
// can't be selected or typed over. The editor takes `indent` as its left padding.
Loader {
    id: root

    required property TextEdit editor
    property var textStyle: null   // a regionStyle, or null for no text
    property bool typing: false

    readonly property var typed: active ? RegionFit.typedList(editor.text, textStyle, editor.font, editor.width) : null
    readonly property int indent: typed?.indent ?? 0

    // Returns a placedMarker for each marker, where the editor draws its line now. The return type is var because
    // list<placedMarker> would turn an empty array into a list of one blank marker.
    function placedMarkers(): var {
        // positionToRectangle doesn't notify. These change when the lines move.
        void [editor.height, editor.contentWidth, editor.contentHeight, editor.leftPadding, editor.horizontalAlignment,
              editor.verticalAlignment]
        return (root.typed?.markers ?? []).map(marker => {
            const word = root.editor.positionToRectangle(marker.at)
            return marker.placedBefore(Qt.point(word.x, word.y + metrics.ascent))
        })
    }

    x: editor.x
    y: editor.y
    active: typing && (textStyle?.isList ?? false)
    sourceComponent: ListMarkers {
        objectName: "inlineListMarkers"
        opacity: root.editor.opacity
        textStyle: root.textStyle
        fontFamily: root.editor.font.family
        pixelSize: root.editor.font.pixelSize
        outlined: false   // the TextEdit draws no outline
        markers: root.placedMarkers()
    }

    FontMetrics {
        id: metrics
        font: root.editor.font
    }
}
