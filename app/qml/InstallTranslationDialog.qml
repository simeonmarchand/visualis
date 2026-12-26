pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Installs the Bible translation in a file that BibleInstaller is reading (#418). It asks for the
// translation's name and why the church may use it, because nothing is installed without a license
// basis (plan 7.1). BiblesPane opens it once a file is chosen.
VDialog {
    id: dialog
    objectName: "installTranslationDialog"
    title: "Install a translation"
    iconName: "file-text"
    preferredWidth: 560
    // Not on a click outside, which would lose what was typed.
    closePolicy: Popup.CloseOnEscape

    readonly property bool reading: BibleInstaller.status === BibleInstaller.Reading
    readonly property bool installing: BibleInstaller.status === BibleInstaller.Installing
    // The file was read, so there's something to fill in.
    readonly property bool ready: BibleInstaller.status === BibleInstaller.Ready || installing
    readonly property string licenseBasis: publicDomain.checked ? "public_domain" : openLicense.checked ? "open_license" : ""
    readonly property string problem: ready
        ? BibleInstaller.problem(abbreviation.text, name.text, licenseBasis, attribution.text) : ""

    function install() {
        BibleInstaller.install(abbreviation.text, name.text, licenseBasis, attribution.text)
    }

    onAboutToShow: {
        for (const field of [abbreviation, name, attribution])
            field.text = ""
        noBasis.checked = true
    }
    onReadyChanged: {
        if (ready && visible)
            abbreviation.forceActiveFocus()
    }
    onClosed: BibleInstaller.cancel()   // nothing to stop once it's installed

    Connections {
        target: BibleInstaller
        function onChanged() {
            if (dialog.visible && BibleInstaller.status === BibleInstaller.Idle && !BibleInstaller.failed)
                dialog.close()
        }
    }

    ConfirmDialog {
        id: replaceConfirm
        objectName: "replaceTranslationDialog"
        property string replaced: ""
        title: "Replace " + abbreviation.text.trim() + "?"
        message: "This library already has " + replaced + " under that abbreviation. The text in this file replaces it. "
                 + "A reading that's live stays as it is on screen."
        acceptText: "Replace"
        onAccepted: dialog.install()
    }

    component FieldLabel: Label {
        font: Theme.fontSection
        color: Theme.textTertiary
    }

    component Field: TextField {
        id: field
        Layout.fillWidth: true
        implicitHeight: 30
        font: Theme.fontBody
        color: Theme.textPrimary
        placeholderTextColor: Theme.textTertiary
        selectionColor: Theme.accentMuted
        selectedTextColor: Theme.textPrimary
        selectByMouse: true
        verticalAlignment: TextInput.AlignVCenter
        leftPadding: Theme.md - 2
        rightPadding: Theme.md - 2
        enabled: !dialog.installing

        background: Rectangle {
            radius: Theme.radiusSm
            color: Theme.bgPanel
            border.width: field.activeFocus ? 1.5 : 1
            border.color: field.activeFocus ? Theme.accent : field.hovered ? Theme.borderStrong : Theme.borderDefault
        }
    }

    contentItem: ColumnLayout {
        spacing: Theme.md

        VCallout {
            objectName: "installProblem"
            Layout.fillWidth: true
            visible: BibleInstaller.failed
            icon: "alert-triangle"
            text: BibleInstaller.report
        }

        Label {
            objectName: "installFile"
            Layout.fillWidth: true
            visible: dialog.reading || dialog.ready
            text: dialog.reading ? "Reading " + BibleInstaller.fileName + "…"
                                 : BibleInstaller.fileName + " has " + BibleInstaller.found + "."
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.Wrap
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dialog.ready && BibleInstaller.notice !== ""
            spacing: Theme.xs + 2

            FieldLabel { text: "Copyright notice in the file" }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(120, noticeText.implicitHeight + 2)
                radius: Theme.radiusSm
                color: Theme.bgPanel
                border.width: 1
                border.color: Theme.borderSubtle

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ScrollBar.vertical: VScrollBar {}

                    TextArea {
                        id: noticeText
                        objectName: "installNotice"
                        readOnly: true
                        text: BibleInstaller.notice
                        textFormat: TextEdit.PlainText
                        font: Theme.fontCaption
                        color: Theme.textSecondary
                        selectionColor: Theme.accentMuted
                        selectedTextColor: Theme.textPrimary
                        selectByMouse: true
                        padding: Theme.md - 2
                        wrapMode: TextArea.Wrap
                        background: Item {}
                        Accessible.name: "Copyright notice in the file"
                    }
                }
            }
        }

        GridLayout {
            Layout.fillWidth: true
            visible: dialog.ready
            columns: 2
            columnSpacing: Theme.md
            rowSpacing: Theme.xs + 2

            FieldLabel { text: "Abbreviation"; Layout.preferredWidth: 130 }
            FieldLabel { text: "Name" }
            Field {
                id: abbreviation
                objectName: "installAbbreviation"
                Layout.fillWidth: false
                Layout.preferredWidth: 130
                maximumLength: 12
                Accessible.name: "Abbreviation"
            }
            Field {
                id: name
                objectName: "installName"
                maximumLength: 100
                Accessible.name: "Name"
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dialog.ready
            enabled: !dialog.installing
            spacing: Theme.xs

            FieldLabel { text: "Why may the church use it?" }

            // Holds the choice while neither is made: radio buttons can't be cleared otherwise.
            RadioButton {
                id: noBasis
                visible: false
                checked: true
            }
            VRadioButton {
                id: publicDomain
                objectName: "installPublicDomain"
                text: "Public domain"
            }
            VRadioButton {
                id: openLicense
                objectName: "installOpenLicense"
                text: "Open license, such as Creative Commons"
            }
            Label {
                Layout.fillWidth: true
                text: "Any other translation needs its publisher's permission, and can't be installed from a file."
                font: Theme.fontCaption
                color: Theme.textTertiary
                wrapMode: Text.WordWrap
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dialog.ready
            spacing: Theme.xs + 2

            FieldLabel { text: openLicense.checked ? "Attribution, shown on the slides" : "Attribution, shown on the slides (optional)" }
            Field {
                id: attribution
                objectName: "installAttribution"
                maximumLength: 300
                Accessible.name: "Attribution, shown on the slides"
            }
        }

        // What's still to fill in, once the operator has started.
        Label {
            objectName: "installMissing"
            Layout.fillWidth: true
            visible: dialog.ready && !dialog.installing
            text: abbreviation.text + name.text + attribution.text + dialog.licenseBasis !== "" ? dialog.problem : ""
            font: Theme.fontCaption
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
    }

    footer: VDialogFooter {
        VButton {
            objectName: "installCancel"
            text: dialog.reading || dialog.ready ? "Cancel" : "Close"
            variant: "secondary"
            onClicked: dialog.reject()
        }

        Item { Layout.fillWidth: true }

        VButton {
            objectName: "installAccept"
            visible: dialog.reading || dialog.ready
            text: dialog.installing ? "Installing…" : "Install"
            enabled: BibleInstaller.status === BibleInstaller.Ready && dialog.problem === ""
            onClicked: {
                replaceConfirm.replaced = BibleInstaller.replaces(abbreviation.text)
                if (replaceConfirm.replaced !== "")
                    replaceConfirm.open()
                else
                    dialog.install()
            }
        }
    }
}
