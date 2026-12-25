pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// One prop (#376) at its place on the output, for the audience's PropsLayer and the dialog's preview. It
// fills the output's area and draws what it's given. A picture that isn't there or won't load draws nothing.
Item {
    id: root

    property liveProp live
    // The width / height of the output that this view stands for, as in AudienceLyrics.
    property real outputAspect: width / height

    // AudienceLyrics draws the words as it draws a slide's, so they look the same in both.
    Loader {
        anchors.fill: parent
        active: !root.live.isPicture
        sourceComponent: AudienceLyrics {
            layerPrefix: "prop"
            showsLive: false
            content: PropBox.words(root.live, root.outputAspect)
            outputAspect: root.outputAspect
        }
    }

    // Decoded off the GUI thread, no larger than it's drawn. A new size or picture keeps the old one until it
    // has loaded, so an edit doesn't blink.
    Image {
        id: picture
        objectName: "propPicture"
        readonly property rect frame: PropBox.pictureFrame(root.live, Qt.size(implicitWidth, implicitHeight),
                                                           root.outputAspect)
        x: frame.x * root.width
        y: frame.y * root.height
        width: frame.width * root.width
        height: frame.height * root.height
        visible: root.live.isPicture && status !== Image.Error
        source: root.live.picture
        sourceSize: Qt.size(Math.ceil(root.width * root.live.size * Screen.devicePixelRatio),
                            Math.ceil(root.height * Screen.devicePixelRatio))
        asynchronous: true
        retainWhileLoading: true
        mipmap: true
    }
}
