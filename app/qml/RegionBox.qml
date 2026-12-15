pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// One text region's box as the outputs draw it (#390). It draws the fill, stroke and box shadow
// with BoxShape, then draws the caller's content inset by the fill's padding. When the template has
// a text shadow, RegionBox draws the content through the shadow effect. The audience and stage
// outputs both draw their regions with RegionBox. Place and size it at the region's frame.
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
    // The box's padding, capped so the content keeps some room. layouttextmeasure.cpp computes the same value.
    readonly property real padPx: Math.min(Math.round(outputHeight * textStyle.boxPadding),
                                           Math.floor(Math.max(0, Math.min(width, height) - 2) / 2))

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

    ShadowEffect {
        id: shadow
        visible: box.textStyle.shadow.enabled
        source: inner
        anchors.fill: inner
        shadow: box.textStyle.shadow
        outputHeight: box.outputHeight
    }
}
