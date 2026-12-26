pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Visualis.Ui

// Sets the shape and sizes of one output's mask on the Displays tab of Settings (#436). Each change shows
// on the output at once, because the operator watches the screen while lining the mask up.
ColumnLayout {
    id: root
    required property string role
    readonly property var mask: OutputMasks.masks[role]
    readonly property bool isOn: mask.shape !== OutputMasks.Off
    // Both outputs have the same controls, so VoiceOver needs the output's name too.
    readonly property string accessibleName: OutputController.role(role).title + " mask"
    spacing: Theme.xs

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

        Repeater {
            model: OutputMasks.sizes

            delegate: RowLayout {
                id: field
                required property var modelData
                visible: modelData.size !== OutputMasks.Corner || root.mask.shape === OutputMasks.RoundedRectangle
                spacing: Theme.sm

                Label {
                    Layout.preferredWidth: 48
                    text: field.modelData.label
                    font: Theme.fontCaption
                    color: Theme.textSecondary
                }

                PercentField {
                    objectName: root.role + "Mask" + field.modelData.label
                    accessibleName: root.accessibleName + ", " + field.modelData.label.toLowerCase()
                    from: field.modelData.smallest
                    to: field.modelData.largest
                    fraction: root.mask[field.modelData.name] / 100
                    onFractionEdited: fraction => OutputMasks.setSize(root.role, field.modelData.size, fraction * 100)
                }
            }
        }

        VButton {
            objectName: root.role + "MaskReset"
            text: "Reset"
            Accessible.name: root.accessibleName + ", reset"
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
