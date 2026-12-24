pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A region's box behind its text: the fill, the stroke and the box's shadow (#390, #400). RegionBox
// draws it on every output and preview. SlideCanvas draws it behind the text being edited. Both use
// this component, so a box looks the same everywhere. Make it fill the region's frame.
Item {
    id: shape

    property regionStyle boxStyle
    // The output's height in pixels. The stroke's width, the radius and the shadow's offset are
    // fractions of this height.
    property real outputHeight
    // Scales the fill's and the stroke's opacity, so the box fades and dims with its text.
    property real dim: 1
    // The rects to fill when the style's fill goes behind each line (#402), from RegionFit.lineBars. Null
    // when the owner doesn't know where the lines are: the fill is then behind the whole box.
    property var bars: null
    property string fillName
    property string strokeName
    property string shadowName

    readonly property bool fillsLines: boxStyle.fill.lines && bars !== null
    readonly property real radiusPx: Math.round(outputHeight * boxStyle.fill.radius)
    // Without antialiasing, a turned box's edges are jagged (#401). An upright box keeps the Rectangle
    // default, which smooths only round corners.
    readonly property bool smoothEdges: radiusPx > 0 || boxStyle.rotation !== 0

    Item {
        id: body
        anchors.fill: parent

        Rectangle {
            objectName: shape.fillName
            anchors.fill: parent
            visible: shape.boxStyle.fill.enabled && !shape.fillsLines
            color: shape.boxStyle.fill.color
            opacity: shape.dim * shape.boxStyle.fill.opacity
            radius: shape.radiusPx
            antialiasing: shape.smoothEdges
        }

        // The bars are opaque and share one layer, which gets the opacity. So where two overlap, the
        // color is no darker. The layer is a pixel larger than the box, which leaves a clear edge that
        // smooths the bars of a turned box.
        Loader {
            anchors.fill: parent
            anchors.margins: -1
            active: shape.boxStyle.fill.enabled && shape.fillsLines
            sourceComponent: Item {
                objectName: shape.fillName + "Lines"
                opacity: shape.dim * shape.boxStyle.fill.opacity
                layer.enabled: true
                layer.smooth: true

                Repeater {
                    model: shape.bars
                    delegate: Rectangle {
                        required property rect modelData
                        x: modelData.x + 1
                        y: modelData.y + 1
                        width: modelData.width
                        height: modelData.height
                        color: shape.boxStyle.fill.color
                        radius: shape.radiusPx
                    }
                }
            }
        }

        // Drawn inside the frame and at least 1 pixel wide, so a small preview still shows it.
        Rectangle {
            objectName: shape.strokeName
            anchors.fill: parent
            visible: shape.boxStyle.boxStroke.enabled && shape.boxStyle.boxStroke.width > 0
            color: "transparent"
            border.color: shape.boxStyle.boxStroke.color
            border.width: Math.max(1, Math.round(shape.outputHeight * shape.boxStyle.boxStroke.width))
            opacity: shape.dim
            radius: shape.radiusPx
            antialiasing: shape.smoothEdges
        }
    }

    // While the shadow is enabled, this takes the body out of the scene, and the effect below draws it. The
    // body isn't hidden with `visible`, because on a GPU a fill or stroke turned on inside a hidden parent is
    // never drawn. This item draws nothing itself.
    ShaderEffectSource {
        visible: false
        sourceItem: shape.boxStyle.boxShadow.enabled ? body : null
        hideSource: true
    }

    // Created only while the shadow is enabled, so the effect itself is never hidden and shown again.
    // On a GPU, an effect that always existed drew nothing at all when the audience revealed its idle
    // layer and showed the effect in the same step, after a slide turned the shadow on. The box changes only
    // when its frame or style changes, or when its bars do, so this effect redraws less often than the
    // text's shadow, which redraws on every slide.
    Loader {
        anchors.fill: body
        active: shape.boxStyle.boxShadow.enabled
        sourceComponent: ShadowEffect {
            objectName: shape.shadowName
            source: body
            shadow: shape.boxStyle.boxShadow
            outputHeight: shape.outputHeight
        }
    }
}
