import QtQuick
import Visualis.Ui

// The livestream output (#386, plan 5.5): the live slide's text, if the church chose it, over a
// solid key color or black, for a capture card or stream encoder to key. It draws no slide
// background and no presentation slide image, since either would cover the key. A view of the live
// state, like the other outputs.
Rectangle {
    id: root
    color: LivestreamLook.backgroundColor

    // Go to black and go to logo (#360) take the text off the stream and leave the key color, so the
    // stream shows only the camera. The logo is for the room's screens.
    Loader {
        anchors.fill: parent
        active: LivestreamLook.showsLyrics
        visible: LiveState.cover === LiveState.None
        sourceComponent: AudienceLyrics {
            objectName: "livestreamLyrics"
            showsImage: false
        }
    }

    // #385's lower-third layer goes here, above the text.
}
