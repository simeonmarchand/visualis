pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The right-click targets of the boxes that a slide shows, over an editor's artboard (#571). Where boxes overlap, the
// box drawn on top gets the click, whichever box is selected.
Item {
    id: boxes

    required property slideContent content
    // The box that a left click picks. It has a target even while it shows nothing, such as on a blank slide.
    property string selectedId: ""
    // Takes a box's id and returns its menu.
    required property var boxMenuFor

    readonly property var regions: content.regions   // read once per change, because each read builds the map anew
    readonly property var ids: Object.keys(regions)
        .filter(id => regions[id].text !== "" || id === selectedId)
        .sort((a, b) => regions[a].order - regions[b].order)

    Repeater {
        model: boxes.ids.length
        delegate: MenuTarget {
            id: box
            required property int index
            readonly property string boxId: boxes.ids[index] ?? ""
            readonly property var style: boxes.regions[boxId]?.style ?? null
            readonly property rect frame: style?.frame ?? Qt.rect(0, 0, 0, 0)

            objectName: "boxMenuTarget_" + boxId
            key: "box:" + boxId
            menuFor: () => boxes.boxMenuFor(box.boxId)
            x: boxes.width * frame.x
            y: boxes.height * frame.y
            width: boxes.width * frame.width
            height: boxes.height * frame.height
            rotation: style?.rotation ?? 0
            markRadius: 0
        }
    }
}
