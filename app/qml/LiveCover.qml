import QtQuick
import Visualis.Ui

// Go to black and go to logo (#360): covers every layer of the audience output while
// LiveState.cover is set. A view of the live state, like the layers under it; the next slide
// or a second press uncovers it. Not #422's output off, which OutputWindow draws itself.
Rectangle {
    // False where the cover doesn't apply (the stage display).
    property bool shown: true

    color: "black"
    visible: shown && LiveState.cover !== LiveState.None

    Image {
        objectName: "coverLogo"
        anchors.fill: parent
        visible: LiveState.cover === LiveState.Logo
        source: visible ? LiveState.logoSource : ""
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        mipmap: true
    }
}
