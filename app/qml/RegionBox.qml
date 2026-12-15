pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import Visualis.Ui

// One text region's box as the outputs draw it (#390). It draws the box (BoxShape: the fill, stroke
// and box shadow), then the caller's content inset by the fill's padding. When the template has a
// text shadow, the box draws the content through the shadow effect. The audience and stage outputs
// both draw their regions with RegionBox. Place and size it at the region's frame.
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
    property string fillName
    property string strokeName
    property string boxShadowName
    property alias shadowName: shadow.objectName
    default property alias content: inner.data

    // The opacity for the caller's text, so the text fades and dims with the box.
    readonly property real contentOpacity: dim * textStyle.opacity
    // The fill's padding, capped so the content keeps some room.
    readonly property real padPx: textStyle.fill.enabled
        ? Math.min(Math.round(outputHeight * textStyle.fill.padding), Math.floor(Math.max(0, Math.min(width, height) - 2) / 2))
        : 0

    BoxShape {
        anchors.fill: parent
        visible: box.hasContent
        boxStyle: box.textStyle
        outputHeight: box.outputHeight
        dim: box.contentOpacity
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

    MultiEffect {
        id: shadow
        visible: box.textStyle.shadow.enabled
        source: inner
        anchors.fill: inner
        shadowEnabled: true
        shadowColor: box.textStyle.shadow.color
        shadowOpacity: box.textStyle.shadow.opacity
        shadowBlur: box.textStyle.shadow.blur
        shadowHorizontalOffset: box.outputHeight * box.textStyle.shadow.offset
        shadowVerticalOffset: box.outputHeight * box.textStyle.shadow.offset
        autoPaddingEnabled: true
    }
}
