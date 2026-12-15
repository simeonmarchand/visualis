pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import Visualis.Ui

// A region's box behind its text: the fill, the stroke and the box's shadow (#390, #400). RegionBox
// draws it on every output and preview, and SlideCanvas draws it behind the text being edited, so a
// box looks the same everywhere. Fill it over the region's frame.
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

        // Drawn inside the frame, at least a pixel wide so a small preview still shows it.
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

    // Made only while the shadow is on. An effect that was always there and switched on while the
    // audience's layer was hidden drew nothing, since the box's rectangles never change to make it
    // redraw. The box changes only with its frame or style, so the effect redraws far less often
    // than the text's shadow, which redraws with every slide.
    Loader {
        anchors.fill: body
        active: shape.boxStyle.boxShadow.enabled
        sourceComponent: MultiEffect {
            objectName: shape.shadowName
            source: body
            shadowEnabled: true
            shadowColor: shape.boxStyle.boxShadow.color
            shadowOpacity: shape.boxStyle.boxShadow.opacity
            shadowBlur: shape.boxStyle.boxShadow.blur
            shadowHorizontalOffset: shape.outputHeight * shape.boxStyle.boxShadow.offset
            shadowVerticalOffset: shape.outputHeight * shape.boxStyle.boxShadow.offset
            autoPaddingEnabled: true
        }
    }
}
