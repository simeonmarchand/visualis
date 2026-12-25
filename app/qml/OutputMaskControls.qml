pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Visualis.Ui

// One output's mask on the Displays tab of Settings (#436): its shape and sizes. Each change shows on
// the output at once, because the operator watches the screen while lining the mask up.
ColumnLayout {
    id: root
    required property string role
    readonly property var mask: OutputMasks.masks[role]
    readonly property bool isOn: mask.shape !== OutputMasks.Off
    spacing: Theme.xs

    component SizeField: RowLayout {
        id: size
        required property string label
        required property string name   // names the field for tests: <role>Mask<name>
        required property real percent
        property real smallest: 0
        property real largest: OutputMasks.largestSide
        signal edited(real percent)
        spacing: Theme.sm

        Label {
            Layout.preferredWidth: 48
            text: size.label
            font: Theme.fontCaption
            color: Theme.textSecondary
        }

        PercentField {
            objectName: root.role + "Mask" + size.name
            from: size.smallest
            to: size.largest
            fraction: size.percent / 100
            onFractionEdited: fraction => size.edited(fraction * 100)
        }
    }

    Label {
        text: "Mask"
        font: Theme.fontCaption
        color: Theme.textSecondary
    }

    VSegmentedControl {
        id: shapes
        objectName: root.role + "MaskShape"
        compact: true
        segmentFocusPolicy: Qt.NoFocus
        model: [{ text: "Off", value: OutputMasks.Off },
                { text: "Rectangle", value: OutputMasks.Rectangle },
                { text: "Rounded", value: OutputMasks.RoundedRectangle },
                { text: "Ellipse", value: OutputMasks.Ellipse }]
        currentIndex: model.findIndex(entry => entry.value === root.mask.shape)
        onActivated: index => OutputMasks.setShape(root.role, model[index].value)
    }

    GridLayout {
        objectName: root.role + "MaskSizes"
        visible: root.isOn
        columns: 2
        columnSpacing: Theme.md
        rowSpacing: Theme.xs

        SizeField {
            label: "Left"
            name: "Left"
            percent: root.mask.left
            onEdited: percent => OutputMasks.setSide(root.role, OutputMasks.Left, percent)
        }

        SizeField {
            label: "Right"
            name: "Right"
            percent: root.mask.right
            onEdited: percent => OutputMasks.setSide(root.role, OutputMasks.Right, percent)
        }

        SizeField {
            label: "Top"
            name: "Top"
            percent: root.mask.top
            onEdited: percent => OutputMasks.setSide(root.role, OutputMasks.Top, percent)
        }

        SizeField {
            label: "Bottom"
            name: "Bottom"
            percent: root.mask.bottom
            onEdited: percent => OutputMasks.setSide(root.role, OutputMasks.Bottom, percent)
        }

        SizeField {
            visible: root.mask.shape === OutputMasks.RoundedRectangle
            label: "Corners"
            name: "Corner"
            smallest: OutputMasks.smallestCorner
            largest: OutputMasks.largestCorner
            percent: root.mask.corner
            onEdited: percent => OutputMasks.setCorner(root.role, percent)
        }

        VButton {
            objectName: root.role + "MaskReset"
            text: "Reset"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            onClicked: OutputMasks.resetSizes(root.role)
        }
    }

    Label {
        Layout.fillWidth: true
        text: "Hides the picture's edges, for a screen that isn't a full rectangle."
              + " Turn on the Focus grid below to line it up."
        font: Theme.fontCaption
        color: Theme.textSecondary
        wrapMode: Text.WordWrap
    }
}
