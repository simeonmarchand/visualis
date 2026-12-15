import QtQuick
import QtQuick.Effects
import Visualis.Ui

// A text's or a box's shadow (#390, #400): draws `source` with `shadow` under it. Offsets are
// fractions of the output's height, down and right.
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
