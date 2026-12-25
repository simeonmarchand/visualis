import QtQuick
import Visualis.Ui

// Draws the slide that SlideExporter is exporting (#606). It's part of the operator window, but nobody sees
// it. It has the picture's own size, so the text is laid out as on an output of that size.
Item {
    // Not `visible: false`: Qt then leaves out parts of the picture, such as a layer's effects.
    opacity: 0
    enabled: false

    SlideImage {
        id: picture
        objectName: "slideExportPicture"
        width: SlideExporter.pictureSize.width
        height: SlideExporter.pictureSize.height
        content: SlideExporter.content
        backgroundAsset: SlideExporter.background
        backgroundColor: SlideExporter.backgroundColor
    }

    Component.onCompleted: SlideExporter.canvas = picture
}
