pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Smaller and larger buttons around a slider, for a slide grid's least tile width. It shows
// `value` and reports the operator's changes through `moved`; the owner keeps the value.
RowLayout {
    id: control
    spacing: 2

    property int value: 220
    property int from: 160
    property int to: 340
    property int step: 30
    // Names the parts for tests: <namePrefix>ZoomOut, <namePrefix>ZoomSlider, <namePrefix>ZoomIn.
    property string namePrefix: ""

    signal moved(int size)

    component ZoomButton: VIconButton {
        Layout.preferredWidth: 24
        Layout.preferredHeight: 24
        Layout.alignment: Qt.AlignVCenter
        iconSize: 14
        focusPolicy: Qt.NoFocus
    }

    ZoomButton {
        objectName: control.namePrefix + "ZoomOut"
        iconName: "zoom-out"
        tooltipText: "Smaller thumbnails"
        enabled: control.value > control.from
        onClicked: control.moved(Math.max(control.from, control.value - control.step))
    }

    VSlider {
        id: slider
        objectName: control.namePrefix + "ZoomSlider"
        Layout.preferredWidth: 72
        Layout.alignment: Qt.AlignVCenter
        implicitHeight: 24
        from: control.from
        to: control.to
        value: control.value
        focusPolicy: Qt.NoFocus
        onMoved: control.moved(Math.round(slider.value))

        VTooltip {
            visible: slider.hovered && !slider.pressed
            text: "Thumbnail size"
        }
    }

    ZoomButton {
        objectName: control.namePrefix + "ZoomIn"
        iconName: "zoom-in"
        tooltipText: "Larger thumbnails"
        enabled: control.value < control.to
        onClicked: control.moved(Math.min(control.to, control.value + control.step))
    }
}
