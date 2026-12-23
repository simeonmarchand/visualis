import QtQuick
import QtMultimedia
import Visualis.Ui

// The background layer as BackgroundPlayer plays it (#98). It draws the player's two slots, each a
// video, a still or a solid color (#399). The slot that is showing or transitioning in is on top.
// Each slot sits at the offset a push transition gives it (#414). The player decides whether a file
// shows whole, and this view places the bars around it (#420). Every other value comes from the player.
Item {
    id: root
    opacity: BackgroundPlayer.opacity
    clip: true   // a pushed slot stays inside a preview or stage picture box

    component SlotView: Item {
        id: view
        required property backgroundSlot slot
        readonly property alias videoSink: video.videoSink
        width: parent.width
        height: parent.height
        x: slot.offset * width
        z: slot.front ? 1 : 0
        opacity: slot.opacity
        visible: slot.kind !== "none" && slot.opacity > 0

        // Where the picture is drawn when all of it shows. It's empty until the picture arrives. A
        // video's picture arrives with its first frame.
        readonly property rect picture: slot.kind === "video" ? videoPicture : stillPicture
        // Image cuts the picture's offset down to a whole pixel, and VideoOutput doesn't. tst_outputs
        // checks that no line shows between the still and its bars.
        readonly property rect stillPicture: Qt.rect(Math.trunc((width - still.paintedWidth) / 2),
                                                     Math.trunc((height - still.paintedHeight) / 2),
                                                     still.paintedWidth, still.paintedHeight)
        // The implicit size is the size as shown. VideoOutput.sourceRect would give a phone's portrait
        // clip its stored size, which is sideways. VideoOutput.contentRect would give this one frame
        // late, because it updates only when the video is drawn.
        readonly property rect videoPicture: {
            if (video.implicitWidth <= 0 || video.implicitHeight <= 0)
                return Qt.rect(0, 0, 0, 0)
            const scale = Math.min(width / video.implicitWidth, height / video.implicitHeight)
            const w = video.implicitWidth * scale
            const h = video.implicitHeight * scale
            return Qt.rect((width - w) / 2, (height - h) / 2, w, h)
        }

        VideoOutput {
            id: video
            anchors.fill: parent
            fillMode: view.slot.fit ? VideoOutput.PreserveAspectFit : VideoOutput.PreserveAspectCrop
            visible: view.slot.kind === "video"
        }
        Image {
            id: still
            objectName: "backgroundStill"
            anchors.fill: parent
            visible: view.slot.kind === "image"
            source: view.slot.image
            cache: false   // each new still has its own URL; keep no old ones around
            fillMode: view.slot.fit ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        }
        Bars {
            objectName: "backgroundBars"
            visible: view.slot.fit && view.picture.width > 0 && view.picture.height > 0
            picture: view.picture
        }
        Rectangle {
            objectName: "backgroundColor"
            anchors.fill: parent
            visible: view.slot.kind === "color"
            color: view.slot.color || "black"
        }
    }

    // The black bars around a picture when all of it shows (#420). They hide the slot beneath while
    // this one fades in. They leave out the picture's own area, because the slot's opacity applies to
    // each child and black behind the picture would darken a fade.
    component Bars: Item {
        id: bars
        required property rect picture
        anchors.fill: parent

        Rectangle { color: "black"; width: bars.picture.x; height: parent.height }
        Rectangle { color: "black"; x: bars.picture.right; width: parent.width - x; height: parent.height }
        Rectangle { color: "black"; x: bars.picture.x; width: bars.picture.width; height: bars.picture.y }
        Rectangle {
            color: "black"
            x: bars.picture.x
            y: bars.picture.bottom
            width: bars.picture.width
            height: parent.height - y
        }
    }

    SlotView { id: slotA; objectName: "backgroundSlotA"; slot: BackgroundPlayer.slotA }
    SlotView { id: slotB; objectName: "backgroundSlotB"; slot: BackgroundPlayer.slotB }

    Component.onCompleted: BackgroundPlayer.addOutput(root, slotA.videoSink, slotB.videoSink)
    // Out of the player while the sinks still exist: the decoder thread delivers to them, and a
    // stage picture box unloads this view mid-service (#392).
    Component.onDestruction: BackgroundPlayer.removeOutput(slotA.videoSink, slotB.videoSink)
}
