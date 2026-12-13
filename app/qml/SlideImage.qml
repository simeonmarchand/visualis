import QtQuick
import Visualis.Ui

// A slide drawn the way the audience output draws it (#392): a background, the text layer, and
// for a mirror of the audience output, the cover and the output-off black. The stage's picture
// boxes draw these at the audience's shape. A view only: it shows what it's given.
//
// It draws through the audience's own components rather than copying the audience window's
// pixels: the windows have separate scene graphs, and a copy would be a GPU-to-CPU read every
// frame. Video is still decoded once, since BackgroundPlayer sends each frame to every view.
Item {
    id: root

    property slideContent content
    // True hides cleared text and fades as the audience output does; false always shows the
    // slide's text and cuts, as a preview.
    property bool showsLive: false
    // True draws the background as the player plays it; false draws `backgroundStill`, if any.
    property bool liveBackground: false
    property url backgroundStill
    // Draws go to black and go to logo (#360), and the black of a turned-off output (#422).
    property bool coverable: false
    property bool turnedOff: false

    clip: true

    Rectangle {
        anchors.fill: parent
        color: "black"   // the audience window's color
    }

    Loader {
        anchors.fill: parent
        active: root.liveBackground
        sourceComponent: BackgroundView {}
    }

    Image {
        objectName: "slideStill"
        anchors.fill: parent
        visible: !root.liveBackground
        source: root.liveBackground ? "" : root.backgroundStill
        fillMode: BackgroundPlayer.fillMode === "fit" ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        asynchronous: true
    }

    AudienceLyrics {
        objectName: "slideLyrics"
        anchors.fill: parent
        content: root.content
        showsLive: root.showsLive
    }

    Loader {
        anchors.fill: parent
        active: root.coverable
        sourceComponent: LiveCover { objectName: "slideCover" }
    }

    Rectangle {
        objectName: "slideOff"
        anchors.fill: parent
        color: "black"
        visible: root.turnedOff
    }
}
