import QtQuick
import QtQuick.Shapes
import Visualis.Ui

// Draws one output's mask (#436), which is black everywhere outside its shape. OutputPicture draws it over
// the output, and the right rail draws it over the audience's live picture. The sizes are percentages, so
// both cut off the same part.
Item {
    id: root
    required property string role
    // The shape of the output that the mask is for, when the mask is drawn at another shape, as in the rail.
    property real outputAspect: width / height
    readonly property var mask: OutputMasks.masks[role]

    // The outer rectangle goes a pixel past the edges, so that no line of light shows there. The inner
    // shape's sides are on whole pixels, so that they are sharp.
    function path(): string {
        if (width <= 0 || height <= 0)
            return ""
        const left = Math.round(width * mask.left / 100)
        const right = width - Math.round(width * mask.right / 100)
        const top = Math.round(height * mask.top / 100)
        const bottom = height - Math.round(height * mask.bottom / 100)
        // An ellipse is a rectangle whose corners take up half of each side.
        let rx = 0
        let ry = 0
        if (mask.shape === OutputMasks.Ellipse) {
            rx = (right - left) / 2
            ry = (bottom - top) / 2
        } else if (mask.shape === OutputMasks.RoundedRectangle) {
            // The radius is a percentage of the visible part's shorter side on the output. Here it is
            // in output heights.
            const partWidth = (right - left) / width * outputAspect
            const partHeight = (bottom - top) / height
            const radius = Math.min(partWidth, partHeight) * mask.corner / 100
            rx = radius / outputAspect * width
            ry = radius * height
        }
        const arc = `A${rx} ${ry} 0 0 1 `
        return `M-1 -1H${width + 1}V${height + 1}H-1Z`
             + `M${left + rx} ${top}H${right - rx}${arc}${right} ${top + ry}V${bottom - ry}${arc}${right - rx} ${bottom}`
             + `H${left + rx}${arc}${left} ${bottom - ry}V${top + ry}${arc}${left + rx} ${top}Z`
    }

    // The Shape is inside an Item, because a Shape takes its own size from its path.
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: "transparent"
            fillColor: "black"
            fillRule: ShapePath.OddEvenFill

            PathSvg {
                path: root.path()
            }
        }
    }
}
