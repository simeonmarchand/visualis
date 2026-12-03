pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Settings → Bibles (Phase 4 spec section 2): the church's translations and why each may be
// used, its default and fallback translation, and the Bible providers' API keys. Keys go to
// the macOS Keychain only.
Dialog {
    id: dialog
    objectName: "biblesDialog"
    title: "Bibles"
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(600, parent.width - 48) : 600
    height: parent ? Math.min(implicitHeight, Math.max(240, parent.height - 48)) : implicitHeight
    padding: 20

    // Only what this build can show: no bundled translation missing from it, nothing turned off.
    readonly property var enabledAbbrevs: BibleLibrary.translations.filter(t => t.ready).map(t => t.abbrev)
    readonly property var bundledAbbrevs: BibleLibrary.translations.filter(t => t.bundled && t.ready).map(t => t.abbrev)

    onOpened: BibleKeys.refresh()

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    background: Rectangle {
        radius: Theme.radiusLg
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault
    }

    header: Item {
        implicitHeight: headerRow.implicitHeight + Theme.lg * 2

        RowLayout {
            id: headerRow
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: 20
                rightMargin: 16
            }
            spacing: Theme.sm + 2

            VIcon {
                name: "file-text"
                size: 18
                color: Theme.accent
                Layout.alignment: Qt.AlignVCenter
            }

            Label {
                text: dialog.title
                font: Theme.fontTitle
                color: Theme.textPrimary
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }

            VIconButton {
                iconName: "x"
                iconSize: 15
                tooltipText: "Close"
                shortcutText: "Esc"
                Layout.alignment: Qt.AlignVCenter
                onClicked: dialog.reject()
            }
        }

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                leftMargin: 1
                rightMargin: 1
            }
            height: 1
            color: Theme.borderSubtle
        }
    }

    contentItem: ScrollView {
        id: bodyScroll
        clip: true
        contentWidth: availableWidth
        implicitHeight: bodyCol.implicitHeight
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: VScrollBar {}

        ColumnLayout {
            id: bodyCol
            width: bodyScroll.availableWidth
            spacing: Theme.md

            VSectionHeader {
                Layout.fillWidth: true
                title: "Translations"
            }

            Repeater {
                model: BibleLibrary.translations

                delegate: RowLayout {
                    id: row
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Theme.sm

                    Label {
                        text: row.modelData.abbrev
                        font: Theme.fontSection
                        color: Theme.textPrimary
                        Layout.preferredWidth: 48
                    }
                    Label {
                        text: row.modelData.name
                        font: Theme.fontBody
                        color: Theme.textSecondary
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    VBadge {
                        text: row.modelData.source
                        tone: "neutral"
                    }
                    VBadge {
                        text: row.modelData.status
                        tone: row.modelData.status === "Ready" ? "success" : "cued"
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
                    model: dialog.enabledAbbrevs
                    currentIndex: dialog.enabledAbbrevs.indexOf(BibleLibrary.defaultTranslation)
                    displayText: currentIndex < 0 ? BibleLibrary.defaultTranslation : currentText
                    onActivated: idx => BibleLibrary.setDefaultTranslation(dialog.enabledAbbrevs[idx])
                }

                Label {
                    text: "Fallback translation"
                    font: Theme.fontBody
                    color: Theme.textSecondary
                }
                VComboBox {
                    id: fallbackChoice
                    objectName: "fallbackTranslationChoice"
                    Layout.fillWidth: true
                    focusPolicy: Qt.NoFocus
                    model: dialog.bundledAbbrevs
                    currentIndex: dialog.bundledAbbrevs.indexOf(BibleLibrary.fallbackTranslation)
                    displayText: currentIndex < 0 ? BibleLibrary.fallbackTranslation : currentText
                    onActivated: idx => BibleLibrary.setFallbackTranslation(dialog.bundledAbbrevs[idx])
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
                color: Theme.cued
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
                }
            }
        }
    }

    footer: Item {
        implicitHeight: footerRow.implicitHeight + Theme.lg * 2

        RowLayout {
            id: footerRow
            anchors {
                right: parent.right
                verticalCenter: parent.verticalCenter
                rightMargin: 20
            }

            VButton {
                text: "Close"
                variant: "primary"
                onClicked: dialog.reject()
            }
        }
    }
}
