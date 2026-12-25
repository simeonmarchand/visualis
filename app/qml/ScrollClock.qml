import QtQuick
import Visualis.Ui

// The time at which a live view draws its scrolling text (#599). An animation's own time advances evenly from frame to
// frame, and TextScroll corrects it toward the awake clock. FrameAnimation can't do this, because its elapsed time is
// the clock's reading in each frame. This object exists and runs only while a view shows scrolling text.
NumberAnimation {
    id: clock

    property real time: 0   // by the awake clock, in milliseconds
    property real elapsed: 0
    property real offset: 0

    function tick() {
        offset = TextScroll.steer(elapsed, offset)
        time = elapsed + offset
    }

    target: clock
    property: "elapsed"
    from: 0
    to: 3600000   // an hour; steer() closes the gap when it starts over
    duration: 3600000
    loops: Animation.Infinite
    onElapsedChanged: tick()
    Component.onCompleted: {
        tick()
        start()
    }
}
