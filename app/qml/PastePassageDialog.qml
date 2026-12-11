pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A reading's text pasted from Bible Gateway, YouVersion, a publisher's site or Planning
// Center notes, for a translation the app can't look up (Phase 4 spec, section 7). The
// preview numbers each verse so the operator can check the parse; verse numbers that don't
// match the reference block OK until the paste or the reference is fixed.
Dialog {
    id: dialog
    title: "Paste " + (reference !== "" ? reference : "passage") + (translation !== "" ? " (" + translation + ")" : "")
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(820, parent.width - 48) : 820
    height: parent ? Math.min(620, parent.height - 48) : 620
    padding: 20
    // Not on a click outside: the paste may be an edit of the reading's stored text.
    closePolicy: Popup.CloseOnEscape

    // The reference the reading shows ("Romans 8:28-39") and the translation pasted.
    property string reference: ""
    property string translation: ""
    // The text to open on: what the reading keeps, to edit it (#207); empty for a new paste.
    property string initialText: ""
    // On OK, the text as pasted: what the reading keeps, and expansion parses again. The
    // dialog stays open: the handler closes it once the text is saved, or sets `problem`.
    signal pasted(string text)
    // Why the text wasn't saved (a busy library, a cap), shown with the paste kept.
    property string problem: ""

    onOpened: {
        problem = ""
        passageArea.text = initialText
        passageArea.forceActiveFocus()
    }

    Connections {
        target: passageArea
        // The reason a save was refused is about the text that was offered, not this one.
        function onTextChanged() { dialog.problem = "" }
    }

    PassagePastePreview {
        id: preview
        reference: dialog.reference
        text: passageArea.text
    }

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    background: Rectangle {
        radius: Theme.radiusLg
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                leftMargin: Theme.radiusLg
                rightMargin: Theme.radiusLg
                topMargin: 1
            }
            height: 1
            color: Theme.innerHighlight
        }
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

    contentItem: ColumnLayout {
        spacing: Theme.md

        // Verse numbers that don't match the reference: shown, never guessed at. Also why the
        // last OK wasn't saved.
        Rectangle {
            objectName: "passageMismatchBanner"
            Layout.fillWidth: true
            visible: dialog.problem !== "" || preview.mismatches.length > 0
            radius: Theme.radiusMd
            color: Theme.warningMuted
            border.width: 1
            border.color: Theme.warningBorder
            Layout.preferredHeight: Math.min(mismatchRow.implicitHeight + Theme.md * 2, 110)
            Layout.maximumHeight: 110

            ScrollView {
                id: mismatchScroll
                anchors.fill: parent
                anchors.margins: Theme.md
                clip: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: VScrollBar {}

                RowLayout {
                    id: mismatchRow
                    width: mismatchScroll.availableWidth
                    spacing: Theme.sm

                    VIcon {
                        name: "alert-triangle"
                        size: 16
                        color: Theme.warning
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 1
                    }

                    Label {
                        objectName: "passageMismatches"
                        Layout.fillWidth: true
                        text: (dialog.problem !== "" ? [dialog.problem] : []).concat(preview.mismatches).join("\n")
                        font: Theme.fontBody
                        wrapMode: Text.WordWrap
                        color: Theme.warning
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.md

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                spacing: Theme.xs + 2

                Label {
                    text: "Pasted text"
                    font: Theme.fontSection
                    color: Theme.textTertiary
                }

                Rectangle {
                    objectName: "passageField"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: Theme.radiusSm
                    color: Theme.bgPanel
                    border.width: passageArea.activeFocus ? 1.5 : 1
                    border.color: passageArea.activeFocus
                                  ? Theme.accent
                                  : (passageArea.hovered ? Theme.borderStrong : Theme.borderDefault)

                    Behavior on border.color {
                        ColorAnimation {
                            duration: Theme.durationFast
                            easing.type: Theme.easingType
                        }
                    }

                    ScrollView {
                        anchors.fill: parent
                        anchors.margins: 1
                        clip: true
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                        ScrollBar.vertical: VScrollBar {}

                        TextArea {
                            id: passageArea
                            objectName: "passageText"
                            font: Theme.fontBody
                            color: Theme.textPrimary
                            placeholderTextColor: Theme.textTertiary
                            selectionColor: Theme.accentMuted
                            selectedTextColor: Theme.textPrimary
                            selectByMouse: true
                            padding: Theme.md - 2
                            placeholderText: "Paste the passage with its verse numbers, as copied from Bible Gateway, YouVersion or the publisher's site."
                            wrapMode: TextArea.Wrap
                            background: Item {}
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                spacing: Theme.xs + 2

                Label {
                    text: "Verses"
                    font: Theme.fontSection
                    color: Theme.textTertiary
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    radius: Theme.radiusSm
                    color: Theme.bgSurface
                    border.width: 1
                    border.color: Theme.borderDefault

                    ScrollView {
                        id: previewScroll
                        anchors.fill: parent
                        anchors.margins: Theme.md - 2
                        clip: true
                        contentWidth: availableWidth
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                        ScrollBar.vertical: VScrollBar {}

                        ColumnLayout {
                            width: previewScroll.availableWidth
                            spacing: Theme.xs

                            Repeater {
                                objectName: "passagePreview"
                                model: preview.verses

                                RowLayout {
                                    id: verseRow
                                    required property var modelData
                                    Layout.fillWidth: true
                                    Layout.topMargin: modelData.paragraph ? Theme.sm : 0
                                    spacing: Theme.sm

                                    Label {
                                        text: verseRow.modelData.label
                                        font: Theme.fontCaption
                                        color: Theme.accent
                                        Layout.alignment: Qt.AlignTop
                                        Layout.preferredWidth: 32
                                        horizontalAlignment: Text.AlignRight
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 2

                                        Label {
                                            Layout.fillWidth: true
                                            text: verseRow.modelData.missing ? "(not in this translation)" : verseRow.modelData.text
                                            font: Theme.fontBody
                                            color: verseRow.modelData.missing ? Theme.textTertiary : Theme.textPrimary
                                            wrapMode: Text.WordWrap
                                        }

                                        // Lines dropped here, such as a heading or "Selah", so
                                        // the operator can see a real line wasn't lost.
                                        Label {
                                            objectName: "passageDroppedHere"
                                            Layout.fillWidth: true
                                            visible: verseRow.modelData.dropped.length > 0
                                            text: "Dropped: " + verseRow.modelData.dropped.join(" · ")
                                            font: Theme.fontCaption
                                            color: Theme.warning
                                            wrapMode: Text.WordWrap
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // What the parse dropped: headings, footnote marks, references, credit lines.
                ScrollView {
                    id: warningsScroll
                    Layout.fillWidth: true
                    Layout.preferredHeight: Math.min(warningsLabel.implicitHeight, 90)
                    visible: warningsLabel.text !== ""
                    clip: true
                    contentWidth: availableWidth
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ScrollBar.vertical: VScrollBar {}

                    Label {
                        id: warningsLabel
                        objectName: "passageWarnings"
                        width: warningsScroll.availableWidth
                        text: preview.warnings.join("\n")
                        font: Theme.fontCaption
                        color: Theme.textTertiary
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
    }

    footer: Item {
        implicitHeight: footerRow.implicitHeight + Theme.lg * 2

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                leftMargin: 1
                rightMargin: 1
            }
            height: 1
            color: Theme.borderSubtle
        }

        RowLayout {
            id: footerRow
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: 20
                rightMargin: 20
            }
            spacing: Theme.sm

            VButton {
                text: "Cancel"
                variant: "secondary"
                onClicked: dialog.reject()
            }

            Item { Layout.fillWidth: true }

            VButton {
                objectName: "passageAccept"
                text: "Use Passage"
                iconName: "check"
                variant: "primary"
                enabled: preview.ok
                onClicked: dialog.pasted(passageArea.text)
            }
        }
    }
}
