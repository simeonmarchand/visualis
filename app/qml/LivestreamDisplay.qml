pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The livestream output (#386, plan 5.5). It draws the live slide's text, if the church chose to
// show it, over a solid key color or black, for a capture card or stream encoder to key. It draws
// no slide background and no presentation slide image, because either would cover the key color.
// Like the other outputs, it is a view of the live state.
Rectangle {
    id: root
    color: LivestreamLook.backgroundColor

    // Works like SlideImage.outputCovered.
    property bool outputCovered: false

    // Works like SlideImage.textChanging(). Black and the logo hide both layers.
    function textChanging(): bool {
        return LiveState.cover === LiveState.None
               && (lowerThird.changing || ((lyrics.item as AudienceLyrics)?.changing ?? false))
    }

    // Go to black and go to logo (#360) take the text off the stream and leave the key color, so the
    // stream shows only the camera. The logo is for the room's screens.
    Loader {
        id: lyrics
        anchors.fill: parent
        active: LivestreamLook.showsLyrics
        visible: LiveState.cover === LiveState.None
        sourceComponent: AudienceLyrics {
            objectName: "livestreamLyrics"
            covered: root.outputCovered
            showsImage: false
        }
    }

    // Lower-third layer (#385, #387), above the text; hidden while black or logo covers the output.
    AudienceLyrics {
        id: lowerThird
        objectName: "livestreamLowerThird"
        layerPrefix: "lowerThird"
        liveLayer: "lowerThird"
        outputRole: "livestream"
        anchors.fill: parent
        visible: LiveState.cover === LiveState.None
        covered: root.outputCovered
        showsLive: true
        showsImage: false
    }
}
