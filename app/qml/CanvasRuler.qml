pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A ruler along the top or left of EditorCanvas (#406). It uses the same reference pixels as the
// canvas's X/Y/W/H readout. 0 is at the slide's edge, and the ruler continues past the slide. It is
// display only, so it has no mouse handling.
Item {
    id: ruler

    property bool vertical: false
    // The canvas's content along this ruler, in screen pixels: its length, its scroll offset, and the
    // slide's position in it.
    required property real contentLength
    required property real contentOffset
    required property real slideStart
    required property real slideLength
    // The slide's length in reference pixels.
    required property int refLength
    // The selected box's extent, as fractions of the slide.
    required property bool markVisible
    required property real markStart
    required property real markLength

    readonly property int thickness: 20
    readonly property real slideScale: slideLength / refLength
    readonly property rulerTicks ticks: RulerScale.ticks(slideScale, -slideStart / slideScale,
                                                         (contentLength - slideStart) / slideScale)
    readonly property int firstLabel: Math.ceil(ticks.first / ticks.perLabel)
    readonly property int lastLabel: Math.floor((ticks.first + ticks.count - 1) / ticks.perLabel)

    implicitWidth: thickness
    implicitHeight: thickness
    clip: true

    // Converts a reference pixel to its position in the content, in screen pixels.
    function contentPosition(value: real): real {
        return Math.round(slideStart + value * slideScale)
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.bgWindow
    }

    // This item covers the whole content and moves with the scroll position, so scrolling creates no
    // ticks.
    Item {
        x: ruler.vertical ? 0 : -ruler.contentOffset
        y: ruler.vertical ? -ruler.contentOffset : 0

        Repeater {
            model: ruler.ticks.count
            delegate: Rectangle {
                required property int index
                readonly property int number: ruler.ticks.first + index
                readonly property int value: number * ruler.ticks.step
                readonly property bool labeled: number % ruler.ticks.perLabel === 0
                readonly property int length: labeled ? ruler.thickness : 6

                objectName: "rulerTick_" + value
                x: ruler.vertical ? 0 : ruler.contentPosition(value)
                y: ruler.vertical ? ruler.contentPosition(value) : 0
                width: ruler.vertical ? length : 1
                height: ruler.vertical ? 1 : length
                color: labeled ? Theme.textTertiary : Theme.borderStrong
            }
        }

        // The labels are separate from the ticks because few ticks have a label.
        Repeater {
            model: ruler.lastLabel - ruler.firstLabel + 1
            delegate: Text {
                required property int index
                readonly property int value: (ruler.firstLabel + index) * ruler.ticks.perLabel * ruler.ticks.step

                objectName: "rulerLabel_" + value
                text: value
                // The left ruler's labels read from bottom to top and end just below their tick.
                rotation: ruler.vertical ? -90 : 0
                transformOrigin: Item.TopLeft
                x: ruler.vertical ? 4 : ruler.contentPosition(value) + 4
                y: ruler.vertical ? ruler.contentPosition(value) + width + 3 : 4
                font: Theme.fontCaption
                color: Theme.textSecondary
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
