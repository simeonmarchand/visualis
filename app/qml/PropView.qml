pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// One prop (#376) at its place on the output, for the audience's PropsLayer and the dialog's preview. It
// fills the output's area and draws the prop it's given. A picture that is missing or won't load draws nothing.
Item {
    id: root

    property liveProp live
    // The width / height of the output that this view stands for, as in AudienceLyrics.
    property real outputAspect: width / height

    // AudienceLyrics draws both these words and a slide's, so they look the same.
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

    // The picture is decoded off the GUI thread. After a change of size or picture, the old one stays until the
    // new one has loaded, so an edit doesn't flicker.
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
        // A phone's photo can be stored sideways (EXIF). sourceSize applies before the turn, so it's a square that
        // holds the drawn picture either way up.
        autoTransform: true
        readonly property int longestSide: Math.ceil(Math.max(root.width * root.live.size, root.height)
                                                     * Screen.devicePixelRatio)
        sourceSize: Qt.size(longestSide, longestSide)
        // The frame has the picture's shape on the output. The view can have another shape, as in the rail.
        fillMode: Image.PreserveAspectFit
        asynchronous: true
        retainWhileLoading: true
        mipmap: true
    }
}
