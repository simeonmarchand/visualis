pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// The translations to show a passage in, with the church's default first (#637). Clicking one picks it and leaves
// the focus in the field where the operator types the passage. The chips wrap, so none is cut off. While they are
// visible, Cmd+T calls passage.pickNext().
Flow {
    id: chips

    required property PassageQuery passage
    signal picked()

    spacing: Theme.xs

    Repeater {
        model: chips.passage.translations

        delegate: AbstractButton {
            id: chip
            required property var modelData

            objectName: "translationChip_" + modelData.abbrev
            width: Math.min(implicitWidth, chips.width)
            implicitHeight: 22
            leftPadding: Theme.sm
            rightPadding: Theme.sm
            focusPolicy: Qt.NoFocus
            hoverEnabled: true
            text: modelData.abbrev
            checked: modelData.abbrev === chips.passage.translation
            onClicked: {
                chips.passage.pick(modelData.abbrev)
                chips.picked()
            }

            contentItem: Text {
                text: chip.text
                textFormat: Text.PlainText
                font: Theme.fontCaption
                color: chip.checked || chip.hovered ? Theme.textPrimary : Theme.textSecondary
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }

            background: Rectangle {
                radius: Theme.radiusSm
                color: chip.checked ? Theme.accentMuted : chip.hovered ? Theme.bgSurfaceHover : Theme.bgSurface
                border.width: 1
                border.color: chip.checked ? Theme.accent : Theme.borderDefault
            }

            VTooltip {
                visible: chip.hovered
                text: chip.modelData.name
                shortcutText: "\u2318T for the next"
            }
        }
    }
}
