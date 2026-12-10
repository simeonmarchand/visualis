pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Settings → General (#261): defaults set once and left alone. For now, how stills fill the
// outputs.
ScrollView {
    id: pane
    objectName: "generalPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    ColumnLayout {
        width: pane.availableWidth
        spacing: Theme.md

        VSectionHeader {
            Layout.fillWidth: true
            title: "Backgrounds"
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.md
            rowSpacing: Theme.sm

            Label {
                text: "Still scaling"
                font: Theme.fontBody
                color: Theme.textSecondary
            }
            VComboBox {
                id: fillModeCombo
                objectName: "backgroundFillMode"
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                model: [{ text: "Fill", value: "fill" }, { text: "Fit", value: "fit" }]
                textRole: "text"
                valueRole: "value"
                function fillIndex(): int { return count > 0 ? indexOfValue(BackgroundPlayer.fillMode) : -1 }
                currentIndex: fillIndex()
                onActivated: {
                    BackgroundPlayer.fillMode = currentValue
                    currentIndex = Qt.binding(fillModeCombo.fillIndex)
                }
            }
        }

        Label {
            Layout.fillWidth: true
            text: "Fill covers the output and crops the edges of a still that's another shape. Fit shows all of it, with bars."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }
    }
}
