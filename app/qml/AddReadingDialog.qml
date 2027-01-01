pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Adds a reading to a service (#206). The dialog reads the reference as the operator types it, in the translation
// picked for it (#637). OK is disabled until the reference can be read.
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
        fetcher: ApiBibles
        text: referenceField.text
    }

    Shortcut {
        sequence: "Ctrl+T"
        enabled: dialog.opened
        onActivated: reading.pickNext()
    }

    onAboutToShow: {
        referenceField.clear()
        reading.startOver()   // the field may have been empty, with a translation picked
    }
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

        // The reference as it was read, or why it can't be read or shown.
        Label {
            objectName: "readingCheck"
            Layout.fillWidth: true
            visible: text !== ""
            text: {
                if (!reading.ok)
                    return reading.query === "" ? "" : reading.error
                if (reading.getting)
                    return reading.progress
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
