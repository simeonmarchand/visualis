import QtQuick
import QtQuick.Effects
import Visualis.Ui

// Draws a text's or a box's shadow (#390, #400). It draws `source` with `shadow` under it. Offsets
// point down and right, as fractions of the output's height.
MultiEffect {
    id: effect

    property textShadow shadow
    // The output's height in pixels.
    property real outputHeight

    shadowEnabled: true
    shadowColor: effect.shadow.color
    shadowOpacity: effect.shadow.opacity
    shadowBlur: effect.shadow.blur
    shadowHorizontalOffset: effect.outputHeight * effect.shadow.offset
    shadowVerticalOffset: effect.outputHeight * effect.shadow.offset
    autoPaddingEnabled: true
}
