pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A ruler along the top or left of EditorCanvas (#406). It is in the reference pixels of the canvas's
// X/Y/W/H readout, with 0 at the slide's edge, and it runs on past the slide. It only shows things, so
// it has no mouse handling.
Item {
    id: ruler

    property bool vertical: false
    // The canvas's content along this ruler, in screen pixels: its length, how far it is scrolled, and
    // where the slide is in it.
    property real contentLength: 0
    property real contentOffset: 0
    property real slideStart: 0
    property real slideLength: 0
    // The slide's length in reference pixels.
    property int refLength: 1
    // The selected box's extent, as fractions of the slide.
    property bool markVisible: false
    property real markStart: 0
    property real markLength: 0

    readonly property int thickness: 20
    readonly property real slideScale: slideLength / refLength
    readonly property rulerTicks ticks: RulerScale.ticks(slideScale, -slideStart / slideScale,
                                                         (contentLength - slideStart) / slideScale)

    implicitWidth: thickness
    implicitHeight: thickness
    clip: true

    Rectangle {
        anchors.fill: parent
        color: Theme.bgWindow
    }

    // It covers the whole content and moves with the scroll position, so scrolling creates no ticks.
    Item {
        x: ruler.vertical ? 0 : -ruler.contentOffset
        y: ruler.vertical ? -ruler.contentOffset : 0

        Repeater {
            model: ruler.ticks.count
            delegate: Item {
                id: tick
                required property int index
                readonly property int number: ruler.ticks.first + index
                readonly property int value: number * ruler.ticks.step
                readonly property bool labeled: number % ruler.ticks.perLabel === 0
                readonly property real position: Math.round(ruler.slideStart + value * ruler.slideScale)

                objectName: "rulerTick_" + value
                x: ruler.vertical ? 0 : position
                y: ruler.vertical ? position : 0

                Rectangle {
                    readonly property int length: tick.labeled ? ruler.thickness : 6
                    width: ruler.vertical ? length : 1
                    height: ruler.vertical ? 1 : length
                    color: tick.labeled ? Theme.textTertiary : Theme.borderStrong
                }
                Text {
                    visible: tick.labeled
                    text: tick.labeled ? tick.value : ""
                    // The left ruler's labels read from bottom to top and end just below their tick.
                    rotation: ruler.vertical ? -90 : 0
                    transformOrigin: Item.TopLeft
                    x: 4
                    y: ruler.vertical ? width + 3 : 4
                    font: Theme.fontCaption
                    color: Theme.textSecondary
                }
            }
        }

        Rectangle {
            objectName: "rulerBoxExtent"
            readonly property real start: ruler.slideStart + ruler.markStart * ruler.slideLength
            readonly property real extent: ruler.markLength * ruler.slideLength
            visible: ruler.markVisible
            x: ruler.vertical ? ruler.thickness - width : start
            y: ruler.vertical ? start : ruler.thickness - height
            width: ruler.vertical ? 3 : extent
            height: ruler.vertical ? extent : 3
            color: Theme.accent
        }
    }
}
