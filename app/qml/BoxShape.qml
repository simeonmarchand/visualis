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
    property string fillName
    property string strokeName
    property string shadowName

    readonly property real radiusPx: Math.round(outputHeight * boxStyle.fill.radius)

    Item {
        id: body
        anchors.fill: parent
        visible: !shape.boxStyle.boxShadow.enabled   // drawn through the shadow effect instead

        Rectangle {
            objectName: shape.fillName
            anchors.fill: parent
            visible: shape.boxStyle.fill.enabled
            color: shape.boxStyle.fill.color
            opacity: shape.dim * shape.boxStyle.fill.opacity
            radius: shape.radiusPx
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
        }
    }

    // Created only while the shadow is enabled. An effect that always existed and was enabled while
    // the audience layer was hidden drew nothing, because the box's rectangles never change and so
    // never trigger a redraw. The box changes only when its frame or style changes, so this effect
    // redraws less often than the text's shadow, which redraws on every slide.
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
