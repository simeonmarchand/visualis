pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// One text region's box as the outputs draw it (#390). It draws the fill, stroke and box shadow
// with BoxShape, then draws the caller's content inset by the fill's padding. When the template has
// a text shadow, RegionBox draws the content through the shadow effect. The audience and stage
// outputs both draw their regions with RegionBox. Place and size it at the region's frame. RegionBox
// mirrors and turns itself about the frame's center (#401).
Item {
    id: box

    property regionStyle textStyle
    // The output's height in pixels. Sizes, padding and offsets are fractions of this height.
    property real outputHeight
    // Scales the box's opacity along with the caller's text, for a fading layer or for the stage's
    // dimmed cleared text.
    property real dim: 1
    // The box shows only when it has content.
    property bool hasContent: true
    // The place of each bar, for a fill behind each line (BoxShape.bars).
    property var bars: null
    property string fillName
    property string strokeName
    property string boxShadowName
    property alias shadowName: shadow.objectName
    default property alias content: inner.data

    // The opacity for the caller's text, so the text fades and dims with the box.
    readonly property real contentOpacity: dim * textStyle.opacity
    // The box's padding, capped so the content keeps some room. regionlayout.cpp computes the same value.
    readonly property real padPx: Math.min(Math.round(outputHeight * textStyle.boxPadding),
                                           Math.floor(Math.max(0, Math.min(width, height) - 2) / 2))

    readonly property Scale _mirror: Scale {
        origin.x: box.width / 2
        origin.y: box.height / 2
        xScale: box.textStyle.flipH ? -1 : 1
        yScale: box.textStyle.flipV ? -1 : 1
    }
    readonly property Rotation _turn: Rotation {
        origin.x: box.width / 2
        origin.y: box.height / 2
        angle: box.textStyle.rotation
    }
    // The first entry applies first, so a mirrored box still turns clockwise. The item's own `rotation`
    // would apply before a flip in this list. The list is empty while the box is upright, so no matrix
    // rounds the box's position.
    transform: box.textStyle.rotation !== 0 || box.textStyle.flipH || box.textStyle.flipV ? [box._mirror, box._turn] : []

    BoxShape {
        anchors.fill: parent
        visible: box.hasContent
        boxStyle: box.textStyle
        outputHeight: box.outputHeight
        dim: box.contentOpacity
        bars: box.bars
        fillName: box.fillName
        strokeName: box.strokeName
        shadowName: box.boxShadowName
    }

    Item {
        id: inner
        anchors.fill: parent
        anchors.margins: box.padPx
        visible: !box.textStyle.shadow.enabled   // drawn through the shadow effect instead
    }

    ShadowEffect {
        id: shadow
        visible: box.textStyle.shadow.enabled
        source: inner
        anchors.fill: inner
        shadow: box.textStyle.shadow
        outputHeight: box.outputHeight
    }
}
