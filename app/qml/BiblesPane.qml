pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// Settings → Bibles (Phase 4 spec section 2): the church's translations and why each may be
// used, installing one from a file (#418), its default and fallback translation, and the Bible
// providers' API keys. The keys are stored only in the macOS Keychain.
ScrollView {
    id: pane
    objectName: "biblesPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    // Only what this build can show: no bundled translation missing from it, nothing turned off.
    readonly property var enabledAbbrevs: BibleLibrary.translations.filter(t => t.ready).map(t => t.abbrev)
    readonly property var bundledAbbrevs: BibleLibrary.translations.filter(t => t.bundled && t.ready).map(t => t.abbrev)

    readonly property bool canRemove: BibleInstaller.status === BibleInstaller.Idle

    VMenu {
        id: translationMenu
        objectName: "translationMenu"
        property var translation: ({})   // as in BibleLibrary.translations
        VMenuItem {
            objectName: "defaultTranslationItem"
            text: "Make Default"
            enabled: pane.enabledAbbrevs.includes(translationMenu.translation.abbrev)
                     && translationMenu.translation.abbrev !== BibleLibrary.defaultTranslation
            onTriggered: BibleLibrary.setDefaultTranslation(translationMenu.translation.abbrev)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "removeTranslationItem"
            text: "Remove…"
            offered: translationMenu.translation.installed ?? false
            enabled: pane.canRemove
            onTriggered: removeDialog.ask(translationMenu.translation.abbrev)
        }
    }

    // Settings calls this each time it opens, as the dialog's onOpened did.
    function shown() {
        BibleKeys.refresh()
    }

    FileDialog {
        id: fileDialog
        objectName: "installTranslationFile"
        title: "Choose a Bible translation"
        nameFilters: ["USFX Bibles (*_usfx.zip *_usfx.xml)", "All files (*)"]
        onAccepted: {
            if (BibleInstaller.read(selectedFile))
                installDialog.open()
        }
    }
    InstallTranslationDialog { id: installDialog }
    RemoveTranslationDialog { id: removeDialog }
    ChooseBiblesDialog { id: chooseDialog }

    ColumnLayout {
        width: pane.availableWidth
        spacing: Theme.md

        VSectionHeader {
            Layout.fillWidth: true
            title: "Translations"
        }

        Repeater {
            model: BibleLibrary.translations

            delegate: Item {
                id: row
                required property var modelData
                objectName: "translationRow" + modelData.abbrev
                Layout.fillWidth: true
                implicitHeight: rowColumn.implicitHeight

                ColumnLayout {
                    id: rowColumn
                    anchors.fill: parent
                    spacing: Theme.xs

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.sm

                        Label {
                            text: row.modelData.abbrev
                            font: Theme.fontSection
                            color: Theme.textPrimary
                            Layout.minimumWidth: 48
                        }
                        Label {
                            text: row.modelData.name
                            font: Theme.fontBody
                            color: Theme.textSecondary
                            elide: Text.ElideRight
                            Layout.fillWidth: true
                        }
                        VButton {
                            objectName: "removeTranslation" + row.modelData.abbrev
                            visible: row.modelData.installed
                            enabled: pane.canRemove
                            text: "Remove…"
                            variant: "ghost"
                            compact: true
                            onClicked: removeDialog.ask(row.modelData.abbrev)
                        }
                        VBadge {
                            text: row.modelData.source
                            tone: "neutral"
                        }
                        VBadge {
                            text: row.modelData.status
                            tone: row.modelData.status === "Ready" ? "success" : "warning"
                        }
                    }
                    Label {
                        objectName: "translationNote" + row.modelData.abbrev
                        Layout.fillWidth: true
                        visible: text !== ""
                        text: row.modelData.note
                        font: Theme.fontCaption
                        color: Theme.warning
                        wrapMode: Text.WordWrap
                    }
                    // API.Bible's terms require the whole notice, the publisher's site and a link to API.Bible.
                    Label {
                        objectName: "translationCopyright" + row.modelData.abbrev
                        Layout.fillWidth: true
                        visible: text !== ""
                        text: row.modelData.copyright
                        textFormat: Text.PlainText
                        font: Theme.fontCaption
                        color: Theme.textTertiary
                        wrapMode: Text.WordWrap
                    }
                    Label {
                        objectName: "translationLinks" + row.modelData.abbrev
                        readonly property string publisher: row.modelData.publisher.toString()
                        visible: row.modelData.fromApi
                        text: (publisher !== "" ? "<a href=\"" + encodeURI(publisher) + "\">Publisher's site</a>  ·  " : "")
                              + "Text from <a href=\"https://api.bible\">API.Bible</a>"
                        textFormat: Text.StyledText
                        font: Theme.fontCaption
                        color: Theme.textTertiary
                        linkColor: Theme.accent
                        onLinkActivated: link => Qt.openUrlExternally(link)
                    }
                }

                MenuTarget {
                    anchors.fill: parent
                    key: "translation:" + row.modelData.abbrev
                    menuFor: () => {
                        translationMenu.translation = row.modelData
                        return translationMenu
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: BibleLibrary.translations.length === 0
            text: "No translations yet. They're registered when a library is open."
            font: Theme.fontBody
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.md

            VButton {
                objectName: "installTranslation"
                text: "Install Translation…"
                variant: "secondary"
                compact: true
                enabled: BibleLibrary.translations.length > 0 && BibleInstaller.status === BibleInstaller.Idle
                onClicked: fileDialog.open()
            }
            Label {
                objectName: "ebibleLink"
                Layout.fillWidth: true
                text: "Public domain and openly licensed translations are on "
                      + "<a href=\"https://ebible.org/find/\">eBible.org</a>. Download the USFX file, then install it here."
                textFormat: Text.StyledText
                font: Theme.fontCaption
                color: Theme.textTertiary
                linkColor: Theme.accent
                wrapMode: Text.WordWrap
                onLinkActivated: link => Qt.openUrlExternally(link)
            }
        }

        Label {
            objectName: "installReport"
            Layout.fillWidth: true
            visible: text !== "" && !installDialog.visible
            text: BibleInstaller.report
            font: Theme.fontCaption
            color: BibleInstaller.failed ? Theme.warning : Theme.textSecondary
            wrapMode: Text.WordWrap
        }

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: Theme.md
            rowSpacing: Theme.sm

            Label {
                text: "Default translation"
                font: Theme.fontBody
                color: Theme.textSecondary
            }
            VComboBox {
                id: defaultChoice
                objectName: "defaultTranslationChoice"
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                model: pane.enabledAbbrevs
                currentIndex: pane.enabledAbbrevs.indexOf(BibleLibrary.defaultTranslation)
                displayText: currentIndex < 0 ? BibleLibrary.defaultTranslation : currentText
                onActivated: idx => BibleLibrary.setDefaultTranslation(pane.enabledAbbrevs[idx])
            }
            Label {
                objectName: "defaultTranslationNote"
                Layout.column: 1
                Layout.row: 1
                Layout.fillWidth: true
                visible: text !== ""
                text: BibleLibrary.defaultNote
                font: Theme.fontCaption
                color: Theme.textTertiary
                wrapMode: Text.WordWrap
            }

            Label {
                Layout.column: 0
                Layout.row: 2
                text: "Fallback translation"
                font: Theme.fontBody
                color: Theme.textSecondary
            }
            VComboBox {
                id: fallbackChoice
                objectName: "fallbackTranslationChoice"
                Layout.column: 1
                Layout.row: 2
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                model: pane.bundledAbbrevs
                currentIndex: pane.bundledAbbrevs.indexOf(BibleLibrary.fallbackTranslation)
                displayText: currentIndex < 0 ? BibleLibrary.fallbackTranslation : currentText
                onActivated: idx => BibleLibrary.setFallbackTranslation(pane.bundledAbbrevs[idx])
            }
        }

        Label {
            Layout.fillWidth: true
            text: "The fallback is used when a translation's text isn't available. It's always a bundled translation, so it works without the internet."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        Label {
            objectName: "biblesStatus"
            Layout.fillWidth: true
            visible: text !== ""
            text: BibleLibrary.status
            font: Theme.fontCaption
            color: Theme.warning
            wrapMode: Text.WordWrap
        }

        VSectionHeader {
            Layout.fillWidth: true
            title: "API keys"
        }

        Label {
            Layout.fillWidth: true
            text: "Each church uses its own keys. They're kept in the macOS Keychain on this Mac."
            font: Theme.fontCaption
            color: Theme.textTertiary
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: BibleKeys.providers

            delegate: ColumnLayout {
                id: providerRow
                required property var modelData
                Layout.fillWidth: true
                spacing: Theme.xs + 2

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm

                    Label {
                        text: providerRow.modelData.name
                        font: Theme.fontSection
                        color: Theme.textPrimary
                        Layout.fillWidth: true
                    }
                    VBadge {
                        text: providerRow.modelData.hasKey ? "Key saved" : "No key"
                        tone: providerRow.modelData.hasKey ? "success" : "neutral"
                        showDot: providerRow.modelData.hasKey
                    }
                }

                Label {
                    objectName: providerRow.modelData.id + "About"
                    Layout.fillWidth: true
                    text: providerRow.modelData.about
                    font: Theme.fontCaption
                    color: Theme.textTertiary
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm

                    TextField {
                        id: keyField
                        objectName: providerRow.modelData.id + "KeyField"
                        Layout.fillWidth: true
                        implicitHeight: 30
                        font: Theme.fontBody
                        color: Theme.textPrimary
                        placeholderTextColor: Theme.textTertiary
                        placeholderText: providerRow.modelData.hasKey ? "Replace the saved key" : "API key"
                        echoMode: TextInput.Password
                        selectByMouse: true
                        verticalAlignment: TextInput.AlignVCenter
                        leftPadding: Theme.md - 2
                        rightPadding: Theme.md - 2
                        onAccepted: saveButton.clicked()

                        background: Rectangle {
                            radius: Theme.radiusSm
                            color: Theme.bgSurface
                            border.width: keyField.activeFocus ? 1.5 : 1
                            border.color: keyField.activeFocus ? Theme.accent : Theme.borderDefault
                        }

                        Connections {
                            target: BibleKeys
                            function onKeySaved(provider: string, ok: bool) {
                                if (ok && provider === providerRow.modelData.id)
                                    keyField.text = ""
                            }
                        }
                    }
                    VButton {
                        id: saveButton
                        text: "Save"
                        variant: "secondary"
                        compact: true
                        enabled: !BibleKeys.busy && keyField.text.trim() !== ""
                        onClicked: BibleKeys.saveKey(providerRow.modelData.id, keyField.text)
                    }
                    VButton {
                        text: "Test key"
                        variant: "secondary"
                        compact: true
                        enabled: !BibleKeys.busy && providerRow.modelData.hasKey
                        onClicked: BibleKeys.testKey(providerRow.modelData.id)
                    }
                    VButton {
                        text: "Remove"
                        variant: "ghost"
                        compact: true
                        enabled: !BibleKeys.busy && providerRow.modelData.hasKey
                        onClicked: BibleKeys.removeKey(providerRow.modelData.id)
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: providerRow.modelData.status
                    font: Theme.fontCaption
                    color: Theme.textSecondary
                    wrapMode: Text.WordWrap
                }

                RowLayout {
                    visible: providerRow.modelData.hasBibles
                    Layout.fillWidth: true
                    spacing: Theme.md

                    VButton {
                        objectName: providerRow.modelData.id + "Choose"
                        text: "Choose translations…"
                        variant: "secondary"
                        compact: true
                        // Also without a key, so that the church's translations can be removed.
                        enabled: !BibleKeys.busy && (providerRow.modelData.hasKey || ApiBibles.available)
                                 && BibleLibrary.translations.length > 0
                        onClicked: chooseDialog.open()
                    }
                    Label {
                        objectName: providerRow.modelData.id + "Link"
                        text: "<a href=\"" + providerRow.modelData.site + "\">api.bible</a>"
                        textFormat: Text.StyledText
                        font: Theme.fontCaption
                        linkColor: Theme.accent
                        onLinkActivated: link => Qt.openUrlExternally(link)
                    }
                    Item { Layout.fillWidth: true }
                }
                Label {
                    objectName: providerRow.modelData.id + "Problem"
                    Layout.fillWidth: true
                    visible: text !== ""
                    text: providerRow.modelData.hasBibles ? ApiBibles.problem : ""
                    font: Theme.fontCaption
                    color: Theme.warning
                    wrapMode: Text.WordWrap
                }
            }
        }

        RowLayout {
            objectName: "oldNltKey"
            Layout.fillWidth: true
            visible: BibleKeys.oldNltKey
            spacing: Theme.md

            Label {
                Layout.fillWidth: true
                text: "Tyndale's own NLT service has closed, so its saved key no longer does anything. NLT now comes from API.Bible."
                font: Theme.fontCaption
                color: Theme.textTertiary
                wrapMode: Text.WordWrap
            }
            VButton {
                objectName: "removeOldNltKey"
                text: "Remove Key"
                variant: "ghost"
                compact: true
                enabled: !BibleKeys.busy
                onClicked: BibleKeys.removeKey("nlt")
            }
        }
    }
}
