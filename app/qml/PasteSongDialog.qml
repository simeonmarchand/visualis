pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// New song from pasted lyrics (MultiTracks, SongSelect, or typed). Section labels on their
// own line ("Verse 1", "[Chorus]") start groups; a blank line starts a new slide; longer
// stanzas are split into 2-line slides.
VDialog {
    id: dialog
    title: "New song from pasted lyrics"
    iconName: "music"
    preferredWidth: 580
    height: parent ? Math.min(620, parent.height - 48) : 620

    // The title to start with, e.g. a Planning Center song's (#55).
    property string initialTitle: ""
    // The new song, now selected in the library.
    signal created(string songId)
    // Why the last OK didn't save (a song over a limit, #83). The dialog stays open with what
    // was typed, so the operator can fix it rather than paste it again.
    property string problem: ""

    onOpened: {
        if (problem !== "")
            return   // reopened to show the problem
        titleField.text = initialTitle
        lyricsArea.text = ""
        titleField.forceActiveFocus()
    }
    onAccepted: {
        if (SongLibrary.createFromPaste(titleField.text, lyricsArea.text)) {
            problem = ""
            created(SongLibrary.selectedId)
        } else {
            problem = SongLibrary.report
        }
    }
    onRejected: problem = ""
    // Once it has finished closing: opening it while it closes does nothing.
    onClosed: if (problem !== "") open()

    contentItem: ColumnLayout {
        spacing: Theme.md

        Rectangle {
            Layout.fillWidth: true
            visible: dialog.problem !== ""
            radius: Theme.radiusMd
            color: Theme.warningMuted
            border.width: 1
            border.color: Theme.warningBorder
            Layout.preferredHeight: Math.min(problemRow.implicitHeight + Theme.md * 2, 110)
            Layout.maximumHeight: 110

            ScrollView {
                id: problemScroll
                anchors.fill: parent
                anchors.margins: Theme.md
                clip: true
                contentWidth: availableWidth
                ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                ScrollBar.vertical: VScrollBar {}

                RowLayout {
                    id: problemRow
                    width: problemScroll.availableWidth
                    spacing: Theme.sm

                    VIcon {
                        name: "alert-triangle"
                        size: 16
                        color: Theme.warning
                        Layout.alignment: Qt.AlignTop
                        Layout.topMargin: 1
                    }

                    Label {
                        objectName: "pasteProblem"
                        Layout.fillWidth: true
                        visible: text !== ""
                        text: dialog.problem
                        font: Theme.fontBody
                        wrapMode: Text.WordWrap
                        color: Theme.warning
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.xs + 2

            Label {
                text: "Title"
                font: Theme.fontSection
                color: Theme.textTertiary
            }

            TextField {
                id: titleField
                objectName: "pasteTitle"
                Layout.fillWidth: true
                implicitHeight: 34
                font: Theme.fontBody
                color: Theme.textPrimary
                placeholderTextColor: Theme.textTertiary
                selectionColor: Theme.accentMuted
                selectedTextColor: Theme.textPrimary
                selectByMouse: true
                verticalAlignment: TextInput.AlignVCenter
                leftPadding: Theme.md - 2
                rightPadding: Theme.md - 2
                placeholderText: "Title"
                KeyNavigation.tab: lyricsArea
                onAccepted: lyricsArea.forceActiveFocus()

                background: Rectangle {
                    radius: Theme.radiusSm
                    color: Theme.bgPanel
                    border.width: titleField.activeFocus ? 1.5 : 1
                    border.color: titleField.activeFocus
                                  ? Theme.accent
                                  : (titleField.hovered ? Theme.borderStrong : Theme.borderDefault)

                    Behavior on border.color {
                        ColorAnimation {
                            duration: Theme.durationFast
                            easing.type: Theme.easingType
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.xs + 2

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.sm

                Label {
                    text: "Lyrics"
                    font: Theme.fontSection
                    color: Theme.textTertiary
                }

                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignRight
                    text: "Blank lines split slides · Section names start groups"
                    font: Theme.fontCaption
                    color: Theme.textTertiary
                    elide: Text.ElideRight
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: Theme.radiusSm
                color: Theme.bgPanel
                border.width: lyricsArea.activeFocus ? 1.5 : 1
                border.color: lyricsArea.activeFocus
                              ? Theme.accent
                              : (lyricsArea.hovered ? Theme.borderStrong : Theme.borderDefault)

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
                        id: lyricsArea
                        objectName: "pasteLyrics"
                        font: Theme.fontBody
                        color: Theme.textPrimary
                        placeholderTextColor: Theme.textTertiary
                        selectionColor: Theme.accentMuted
                        selectedTextColor: Theme.textPrimary
                        selectByMouse: true
                        padding: Theme.md - 2
                        placeholderText: "Verse 1\nAmazing grace how sweet the sound\nThat saved a wretch like me\n\nChorus\n…"
                        wrapMode: TextArea.Wrap
                        background: Item {}
                    }
                }
            }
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
            text: "Create Song"
            iconName: "plus"
            variant: "primary"
            onClicked: dialog.accept()
        }
    }
}
