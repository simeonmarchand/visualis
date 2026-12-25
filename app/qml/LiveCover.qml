import QtQuick
import Visualis.Ui

// Go to black and go to logo (#360). This covers every layer of the audience output while
// LiveState.cover is set. It is a view of the live state, like the layers under it. The next
// slide or a second press uncovers it. Turning an output off (#422) is separate, and OutputPicture
// draws that.
Rectangle {
    id: cover
    // False where the cover doesn't apply, as on the stage display.
    property bool shown: true
    // Whether the cover is up. `visible` is also false while an effect draws the cover's parent (AudienceLyrics.onScreen).
    readonly property bool up: shown && LiveState.cover !== LiveState.None

    color: "black"
    visible: up

    Image {
        objectName: "coverLogo"
        anchors.fill: parent
        visible: LiveState.cover === LiveState.Logo
        // Loaded before the first press, so going to the logo is a cut. A logo whose file is
        // missing has no source, so the cover shows black.
        source: cover.shown ? LiveState.logoSource : ""
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        mipmap: true
    }
}
