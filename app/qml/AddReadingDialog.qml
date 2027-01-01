pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Adds a reading to a service (#206). The reference is read as it's typed, in the translation picked for it (#637).
// OK waits until it reads.
VDialog {
    id: dialog
    title: "New reading"
    iconName: "edit"

    property string serviceId: ""

    function openFor(service: string) {
        serviceId = service
        open()
    }

    PassageQuery {
        id: reading
        bibles: BibleLibrary
        text: referenceField.text
    }

    Shortcut {
        sequence: "Ctrl+T"
        enabled: dialog.opened
        onActivated: reading.pickNext()
    }

    onAboutToShow: referenceField.clear()   // and with it the last pick
    onOpened: referenceField.forceActiveFocus()
    onAccepted: ServiceList.addScripture(serviceId, reading.query, -1, reading.translation)

    contentItem: ColumnLayout {
        spacing: Theme.xs + 2

        Label {
            text: "Reference"
            font: Theme.fontSection
            color: Theme.textTertiary
        }

        VTextField {
            id: referenceField
            objectName: "readingReference"
            Layout.fillWidth: true
            placeholderText: "e.g. Romans 8:28-39"
            onAccepted: if (reading.ok) dialog.accept()
        }

        // What it reads as, or why it can't be read or shown.
        Label {
            objectName: "readingCheck"
            Layout.fillWidth: true
            visible: text !== ""
            text: {
                if (!reading.ok)
                    return reading.query === "" ? "" : reading.error
                return reading.problem !== "" ? reading.problem : reading.reference + " (" + reading.translation + ")"
            }
            color: reading.ok && reading.problem === "" ? Theme.textSecondary : Theme.warning
            font: Theme.fontCaption
            wrapMode: Text.WordWrap
        }

        TranslationChips {
            Layout.fillWidth: true
            passage: reading
        }
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            onClicked: dialog.reject()
        }

        Item { Layout.fillWidth: true }

        VButton {
            objectName: "readingOk"
            text: "OK"
            variant: "primary"
            enabled: reading.ok
            onClicked: dialog.accept()
        }
    }
}
