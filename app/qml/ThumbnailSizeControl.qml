pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// Smaller and larger buttons around a slider, for a grid's minimum tile width. It shows
// `value` and reports the operator's changes through `moved`. The owner stores the value.
RowLayout {
    id: control
    spacing: 2

    required property int value
    required property int from
    required property int to
    // The sizes that the buttons set. A button is disabled when its size is `value`.
    property int smaller: Math.max(from, value - 30)
    property int larger: Math.min(to, value + 30)
    // Names the parts for tests: <namePrefix>ZoomOut, <namePrefix>ZoomSlider, <namePrefix>ZoomIn.
    property string namePrefix: ""
    readonly property bool canShrink: smaller < value
    readonly property bool canGrow: larger > value

    signal moved(int size)

    function shrink() { control.moved(control.smaller) }
    function grow() { control.moved(control.larger) }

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
        enabled: control.canShrink
        onClicked: control.shrink()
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
        // The slider clamps a value above its maximum, and would stay there when the maximum increases.
        onToChanged: value = Qt.binding(() => control.value)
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
        enabled: control.canGrow
        onClicked: control.grow()
    }
}
