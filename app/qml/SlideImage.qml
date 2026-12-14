import QtQuick
import Visualis.Ui

// A slide as the audience output draws it: a background, the text layer, and, for the audience,
// the cover and the black of a turned-off output. The audience output is this (OutputWindow), and
// the stage's picture boxes draw it too (#392), so a mirror of the audience is the same component.
// A view only: it shows what it's given.
//
// The stage draws its own copy rather than the audience window's pixels: the windows have
// separate scene graphs, and a copy would be a GPU-to-CPU read every frame. Video is still decoded
// once, since BackgroundPlayer sends each frame to every view.
Item {
    id: root

    property slideContent content: LiveState.content
    // True draws exactly what the audience sees: cleared text hidden, the slide's transitions, go
    // to black or logo (#360), and black while the audience output is off (#422). False always
    // shows the slide's text and cuts, as a preview.
    property bool mirrorsAudience: false
    // True draws the background as the player plays it; false draws `backgroundStill`, if any.
    property bool liveBackground: false
    property url backgroundStill

    clip: true

    Rectangle {
        anchors.fill: parent
        color: "black"   // the audience window's color
    }

    // Independent of the text, so slide changes never touch it.
    Loader {
        anchors.fill: parent
        active: root.liveBackground
        sourceComponent: BackgroundView { objectName: "background" }
    }

    Image {
        objectName: "backgroundStill"
        anchors.fill: parent
        visible: !root.liveBackground
        source: root.liveBackground ? "" : root.backgroundStill
        fillMode: BackgroundPlayer.fillMode === "fit" ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        asynchronous: true
    }

    AudienceLyrics {
        objectName: "audienceLyrics"
        anchors.fill: parent
        content: root.content
        showsLive: root.mirrorsAudience
    }

    // The cover is live state, so the next slide uncovers it.
    LiveCover {
        objectName: "liveCover"
        anchors.fill: parent
        shown: root.mirrorsAudience
    }

    Rectangle {
        objectName: "audienceOff"
        anchors.fill: parent
        color: "black"
        visible: root.mirrorsAudience && OutputController.turnedOff.includes("audience")
    }
}
