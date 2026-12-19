import QtQuick
import QtMultimedia
import Visualis.Ui

// The background layer as BackgroundPlayer plays it (#98). It draws the player's two slots, each a
// video, a still or a solid color (#399). The slot that is showing or transitioning in is on top.
// Each slot sits at the offset a push transition gives it (#414). This view has no logic of its own,
// and every value comes from the player.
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

        VideoOutput {
            id: video
            anchors.fill: parent
            fillMode: VideoOutput.PreserveAspectCrop
            visible: view.slot.kind === "video"
        }
        Image {
            objectName: "backgroundStill"
            anchors.fill: parent
            visible: view.slot.kind === "image"
            source: view.slot.image
            cache: false   // each new still has its own URL; keep no old ones around
            fillMode: BackgroundPlayer.fillMode === "fit" ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        }
        Rectangle {
            objectName: "backgroundColor"
            anchors.fill: parent
            visible: view.slot.kind === "color"
            color: view.slot.color || "black"
        }
    }

    SlotView { id: slotA; objectName: "backgroundSlotA"; slot: BackgroundPlayer.slotA }
    SlotView { id: slotB; objectName: "backgroundSlotB"; slot: BackgroundPlayer.slotB }

    Component.onCompleted: BackgroundPlayer.addOutput(slotA.videoSink, slotB.videoSink)
    // Out of the player while the sinks still exist: the decoder thread delivers to them, and a
    // stage picture box unloads this view mid-service (#392).
    Component.onDestruction: BackgroundPlayer.removeOutput(slotA.videoSink, slotB.videoSink)
}
