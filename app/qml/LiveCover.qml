import QtQuick
import Visualis.Ui

// Go to black and go to logo (#360): covers every layer of the audience output while
// LiveState.cover is set. A view of the live state, like the layers under it; the next slide
// or a second press uncovers it. Not #422's output off, which OutputWindow draws itself.
Rectangle {
    color: "black"
    visible: LiveState.cover !== ""

    Image {
        objectName: "coverLogo"
        anchors.fill: parent
        visible: LiveState.cover === "logo"
        source: visible ? LiveState.logoSource : ""
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        mipmap: true
    }
}
