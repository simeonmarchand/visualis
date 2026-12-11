import QtQuick
import QtQuick.Controls

// A slider for dark panels. It has a recessed pill track, a fill up to the value that turns accent on hover,
// and a light handle with a focus ring.
Slider {
    id: slider
    hoverEnabled: true
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    background: Rectangle {
        x: slider.leftPadding
        y: slider.topPadding + slider.availableHeight / 2 - height / 2
        implicitWidth: 72
        implicitHeight: 4
        width: slider.availableWidth
        height: implicitHeight
        radius: Theme.radiusPill
        color: Theme.bgSurface
        border.width: 1
        border.color: Theme.borderSubtle

        Rectangle {
            objectName: "sliderFill"
            width: slider.visualPosition * parent.width
            height: parent.height
            radius: Theme.radiusPill
            color: slider.pressed || slider.hovered ? Theme.accent : Theme.borderStrong

            Behavior on color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }
        }
    }

    handle: Rectangle {
        x: slider.leftPadding + slider.visualPosition * (slider.availableWidth - width)
        y: slider.topPadding + slider.availableHeight / 2 - height / 2
        implicitWidth: 12
        implicitHeight: 12
        radius: Theme.radiusPill
        color: slider.pressed ? Theme.accent : Theme.textPrimary
        border.width: slider.visualFocus ? 2 : 1
        border.color: slider.visualFocus ? Theme.accent
                    : (slider.pressed || slider.hovered ? Theme.borderStrong : Theme.borderDefault)
        scale: slider.pressed ? 1.12 : (slider.hovered ? 1.06 : 1.0)

        Behavior on scale {
            NumberAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }
        Behavior on color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }
    }
}
