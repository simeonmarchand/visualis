pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Draws a scrolling box's text as one line that moves through the box (#599). It clips the line at its own edges, so
// make it the size of the box inside its padding. A still view shows the line from its beginning.
Item {
    id: root
    clip: true

    property string textName
    property scrollLine line
    property regionStyle textStyle
    property real letterSpacing
    // The line's place in its path, from TextScroll.passes().
    property scrollPass pass
    // True on a live view.
    property bool moves: false
    // Whether this is on screen now. The caller says so, because an item that is drawn through the shadow effect is
    // hidden itself.
    property bool shown: true
    // The audience output has another shape, so `pass` is out of date.
    signal outputChanged()

    readonly property real phase: pass.phaseAt(clock.time)
    readonly property real path: width + words.width

    Text {
        id: words
        objectName: root.textName
        x: root.moves ? (root.line.toRight ? root.phase * root.path - width : root.width - root.phase * root.path)
                      : (root.line.toRight ? root.width - width : 0)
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

    // An animation's own time moves evenly from frame to frame. FrameAnimation's doesn't, because it reads the clock.
    NumberAnimation {
        id: clock
        objectName: root.textName + "Scroll"
        property real elapsed: 0
        property real offset: root.moves ? TextScroll.now() : 0
        property real time: offset   // by the awake clock
        target: clock
        property: "elapsed"
        running: root.moves && root.shown
        loops: Animation.Infinite
        from: 0
        to: 3600000
        duration: 3600000
        onElapsedChanged: {
            offset = TextScroll.steer(elapsed, offset)
            time = elapsed + offset
        }
    }

    Connections {
        target: root.moves ? TextScroll : null
        function onOutputChanged() {
            root.outputChanged()
        }
    }
}
