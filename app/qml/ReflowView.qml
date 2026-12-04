pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Reflow mode (#158): the song's lyrics as plain text, "[Label]" headers and blank-line slide
// breaks, each group once in the song's group order (#185), beside a preview of those slides
// that follows each typing pause and shows the slide the cursor is on.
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

    // The slide the text cursor is on (#185). The preview shows it; nothing goes live.
    property string cursorKey

    function followCursor() {
        cursorKey = view.session.slideKeyAt(lyricsArea.text, lyricsArea.cursorPosition)
    }

    Connections {
        target: view.session
        function onLeavingDocument() { view.applyPendingLyrics() }
        function onLyricsReset() {
            lyricsArea.text = view.session.lyrics
            lyricsDirty.stop()
            view.followCursor()
        }
        // A group typed in has a slide once the typing pause applies it.
        function onChanged() { view.followCursor() }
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
                    // The song may have opened before this view was made, missing its lyricsReset.
                    Component.onCompleted: text = view.session.lyrics
                    onTextChanged: if (activeFocus) lyricsDirty.restart()
                    onCursorPositionChanged: view.followCursor()
                    onActiveFocusChanged: if (!activeFocus) view.applyPendingLyrics()
                }
            }

            SongPreview {
                objectName: "reflowPreview"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                session: view.session
                slides: view.session.groupSlides   // each group once, as the text has them
                currentKey: view.cursorKey
            }
        }
    }
}
