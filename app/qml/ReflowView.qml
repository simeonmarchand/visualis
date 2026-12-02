pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Reflow mode (#158): the song's lyrics as plain text, "[Label]" headers and blank-line slide
// breaks, beside a preview that follows each typing pause.
SongSessionView {
    id: view
    objectName: "reflowView"

    readonly property bool dialogOpen: false

    function commitPending() {
        applyPendingLyrics()
        view.session.flush()
    }

    // Lyrics waiting for the typing pause.
    function applyPendingLyrics() {
        if (lyricsDirty.running) {
            lyricsDirty.stop()
            view.session.applyLyrics(lyricsArea.text)
        }
    }

    Connections {
        target: view.session
        function onLeavingDocument() { view.applyPendingLyrics() }
        function onLyricsReset() {
            lyricsArea.text = view.session.lyrics
            lyricsDirty.stop()
        }
    }

    // Typing saves after a short pause, not on every key.
    Timer {
        id: lyricsDirty
        interval: 600
        onTriggered: view.session.applyLyrics(lyricsArea.text)
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.sm
        visible: view.session.loaded

        Label {
            Layout.fillWidth: true
            text: view.session.title
            font: Theme.fontTitle
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            text: "[Verse 1] starts a group, a blank line starts a slide, (blank) is an empty slide"
            color: Theme.textSecondary
            font: Theme.fontCaption
            wrapMode: Text.WordWrap
        }
        Label {
            objectName: "reflowProblems"
            Layout.fillWidth: true
            visible: text !== ""
            text: view.problems
            wrapMode: Text.WordWrap
            color: Theme.cued
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.lg

            ScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1   // half each with the preview
                TextArea {
                    id: lyricsArea
                    objectName: "lyricsText"
                    font.pixelSize: Theme.fontSizeBody + 1
                    wrapMode: TextArea.Wrap
                    selectByMouse: true
                    padding: Theme.md
                    background: Rectangle {
                        color: Theme.bgSurface
                        radius: Theme.radiusSm
                        border.color: lyricsArea.activeFocus ? Theme.accent : Theme.borderDefault
                    }
                    onTextChanged: if (activeFocus) lyricsDirty.restart()
                    onActiveFocusChanged: if (!activeFocus) view.applyPendingLyrics()
                }
            }

            SongPreview {
                objectName: "reflowPreview"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                session: view.session
            }
        }
    }
}
