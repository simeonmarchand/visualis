import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A deck being converted (#348): what it's doing, how many slides are drawn, and a way to stop it.
// Shown only while DeckImporter is busy.
ColumnLayout {
    objectName: "deckProgress"
    spacing: Theme.xs
    visible: DeckImporter.busy

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.xs + 2

        Label {
            objectName: "deckProgressText"
            Layout.fillWidth: true
            text: DeckImporter.progress
            wrapMode: Text.WordWrap
            font: Theme.fontCaption
            color: Theme.textSecondary
        }
        VButton {
            objectName: "cancelDeckImport"
            text: "Cancel"
            iconName: "x"
            variant: "danger"
            compact: true
            focusPolicy: Qt.NoFocus
            onClicked: DeckImporter.cancel()
        }
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 3
        radius: height / 2
        color: Theme.borderSubtle
        visible: DeckImporter.deck.slideCount > 0

        Rectangle {
            width: parent.width * DeckImporter.deck.slidesDone / Math.max(1, DeckImporter.deck.slideCount)
            height: parent.height
            radius: parent.radius
            color: Theme.accent
        }
    }
}
