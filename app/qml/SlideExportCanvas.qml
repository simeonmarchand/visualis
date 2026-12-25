import QtQuick
import Visualis.Ui

// Draws the slide that SlideDrawer requests during a slide export (#606). It's part of the operator window, but
// nobody sees it. It has the picture's own size, so the text is laid out as on an output of that size.
Item {
    id: root
    readonly property SlideDrawer drawer: SlideExporter.drawer

    // This doesn't use `visible: false`, because Qt then leaves out parts of the picture, such as a layer's effects.
    opacity: 0
    enabled: false

    SlideExportItem {
        id: canvas
        width: root.drawer.pictureSize.width
        height: root.drawer.pictureSize.height
        loading: picture.loading
        imageFailed: picture.imageFailed

        SlideImage {
            id: picture
            anchors.fill: parent
            content: root.drawer.content
            backgroundAsset: root.drawer.background
            backgroundColor: root.drawer.backgroundColor
        }
    }

    Component.onCompleted: drawer.canvas = canvas
}
