pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Draws a scrolling box's text as one line that moves through the box (#599). This item clips the line at its own edges,
// so give it the size of the box inside its padding. A still view shows the line from its beginning.
Item {
    id: root
    clip: true

    property string textName
    property scrollLine line
    property regionStyle textStyle
    property real letterSpacing
    // True on a live view, which draws the line at the position that `pass` gives for `time`. `pass` comes from
    // TextScroll.passes().
    property bool moves: false
    property scrollPass pass
    property real time: 0

    readonly property real phase: pass.phaseAt(time)
    readonly property bool toRight: textStyle.scroll.toRight
    readonly property real path: width + words.width

    Text {
        id: words
        objectName: root.textName
        x: root.moves ? (root.toRight ? root.phase * root.path - width : root.width - root.phase * root.path)
                      : (root.toRight ? root.width - width : 0)
        height: root.height
        text: root.line.text
        textFormat: Text.PlainText
        verticalAlignment: root.textStyle.verticalAlignment
        font.family: root.textStyle.fontFamily
        font.pixelSize: root.line.pixelSize
        font.weight: root.textStyle.weight
        font.italic: root.textStyle.italic
        font.underline: root.textStyle.underline
        font.strikeout: root.textStyle.strikeout
        font.capitalization: root.textStyle.capitalization
        font.letterSpacing: root.letterSpacing
        color: root.textStyle.color
        style: root.textStyle.outline.width > 0 ? Text.Outline : Text.Normal
        styleColor: root.textStyle.outline.color
    }
}
