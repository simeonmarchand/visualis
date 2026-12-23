pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Reflow mode (#158): the song's lyrics as plain text, "[Label]" headers and blank-line slide
// breaks, each group once in the song's group order (#185), beside a preview of those slides
// that follows each typing pause and shows the slide the cursor is on. For a reading of the
// service (#206), its verses slide by slide, where each verse can start a slide or join the one
// before.
SongSessionView {
    id: view
    objectName: "reflowView"
    documentLoaded: showsReading ? readingSession.loaded : session.loaded
    emptyPrompt: showsReading ? "That reading is no longer in the open service" : "Pick a song in the sidebar"

    // A reading instead of the song, while `showsReading`.
    required property PassageEditor readingSession
    property bool showsReading: false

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

    // Applies the typing waiting for a pause and ends its undo step (#404): the next typing, on
    // another slide or after the text loses focus, undoes on its own. A key of "" is text not yet
    // applied, such as a new slide being typed: the pause applies it, and the step ends when the
    // key settles on that slide.
    function endTypingStep() {
        applyPendingLyrics()
        view.session.endTypingStep()
    }
    onCursorKeyChanged: if (cursorKey !== "") endTypingStep()

    // The slide the text cursor is on (#185). The preview shows it; nothing goes live.
    // Through `groups` too, so it's found again once a typing pause applies the text: a new
    // group has a slide then.
    readonly property string cursorKey: view.session.groups.length > 0
        ? view.session.slideKeyAt(lyricsArea.text, lyricsArea.cursorPosition) : ""

    // Which slide of the song or reading is live (#578).
    LiveDocument {
        id: liveDocument
        documentId: view.showsReading ? view.readingSession.documentId : view.session.documentId
        slideKeys: view.showsReading ? view.readingSession.previewSlides.map(s => s.key) : []
    }
    readonly property string onScreenText: liveDocument.live ? LiveMark.sentence : ""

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
        visible: view.session.loaded && !view.showsReading

        // As tall as the bar at least, so the text below stays put when the bar comes or goes.
        RowLayout {
            Layout.fillWidth: true
            Layout.minimumHeight: songBar.implicitHeight
            Label {
                Layout.fillWidth: true
                text: view.session.title
                font: Theme.fontTitle
                elide: Text.ElideRight
            }
            OnScreenBar {
                id: songBar
                objectName: "reflowOnScreenBar"
                text: view.onScreenText
                lit: LiveMark.onScreen
            }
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
            color: Theme.warning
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
                    // Always kept free for the live mark, so the lines never wrap differently for it.
                    rightPadding: Theme.md + liveMetrics.implicitWidth + Theme.sm
                    background: Rectangle {
                        color: Theme.bgSurface
                        radius: Theme.radiusSm
                        border.color: lyricsArea.activeFocus ? Theme.accent : Theme.borderDefault
                    }
                    // The song may have opened before this view was made, missing its lyricsReset.
                    Component.onCompleted: text = view.session.lyrics
                    onTextChanged: if (activeFocus) lyricsDirty.restart()
                    onActiveFocusChanged: if (!activeFocus) view.endTypingStep()

                    // The live slide's mark, beside the first line of its block (#578). It's over the text
                    // and not in it, so the text, the caret and the scroll place don't change.
                    LiveBadge {
                        objectName: "reflowLive"
                        // Through `groups` too, as cursorKey is.
                        readonly property int start: liveDocument.slideKey !== "" && view.visible
                                                     && !view.showsReading && view.session.groups.length > 0
                            ? view.session.slideStart(lyricsArea.text, liveDocument.slideKey) : -1
                        // Read again when the lines wrap differently.
                        readonly property rect line: start >= 0 && lyricsArea.contentHeight > 0 && lyricsArea.width > 0
                            ? lyricsArea.positionToRectangle(start) : Qt.rect(0, 0, 0, 0)
                        visible: start >= 0
                        x: lyricsArea.width - width - Theme.md
                        y: Math.round(line.y + (line.height - height) / 2)
                    }
                    // Never shown: the width of the longest mark.
                    VBadge {
                        id: liveMetrics
                        visible: false
                        text: "CLEARED"
                    }
                }
            }

            SongPreview {
                objectName: "reflowPreview"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                slides: view.session.groupSlides   // each group once, as the text has them
                currentKey: view.cursorKey
                liveKey: view.showsReading ? "" : liveDocument.slideKey
            }
        }
    }

    // A reading: each break is saved by verse, so it stays when the passage is split again.
    ColumnLayout {
        objectName: "reflowReading"
        anchors.fill: parent
        spacing: Theme.sm
        visible: view.showsReading && view.readingSession.loaded

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                text: view.readingSession.title
                font: Theme.fontTitle
                elide: Text.ElideRight
            }
            OnScreenBar {
                objectName: "readingOnScreenBar"
                text: view.onScreenText
                lit: LiveMark.onScreen
            }
            VButton {
                objectName: "resetReadingBreaks"
                text: "Reset breaks"
                compact: true
                enabled: view.readingSession.breaksMoved
                onClicked: view.readingSession.resetBreaks()
            }
        }
        Label {
            Layout.fillWidth: true
            text: "Tick a verse to start a slide there; untick it to join the slide before."
            color: Theme.textSecondary
            font: Theme.fontCaption
            wrapMode: Text.WordWrap
        }
        Label {
            objectName: "reflowReadingProblems"
            Layout.fillWidth: true
            visible: text !== ""
            text: view.readingSession.warnings.join("\n")
            wrapMode: Text.WordWrap
            color: Theme.warning
        }

        ListView {
            id: verseList
            objectName: "reflowVerses"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            spacing: 2
            model: view.readingSession.verses
            ScrollBar.vertical: VScrollBar {}

            delegate: ColumnLayout {
                id: verseRow
                required property var modelData
                required property int index
                width: ListView.view.width
                spacing: 2

                Label {
                    visible: verseRow.modelData.startsSlide
                    Layout.topMargin: verseRow.index > 0 ? Theme.sm : 0
                    text: "Slide " + (verseRow.modelData.slide + 1)
                    font: Theme.fontSection
                    color: Theme.textSecondary

                    // Beside the text and out of the layout, so the verses don't move (#578).
                    LiveBadge {
                        objectName: "verseSlideLive"
                        visible: verseRow.modelData.startsSlide && verseRow.modelData.slide === liveDocument.row
                        anchors.left: parent.right
                        anchors.leftMargin: Theme.sm
                        anchors.verticalCenter: parent.verticalCenter
                        height: 18
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm

                    VCheckBox {
                        objectName: "verseBreak_" + verseRow.modelData.id + (verseRow.modelData.continued ? "_continued" : "")
                        // The first verse always starts the first slide, and no break goes inside
                        // a verse: a cut verse's later part keeps the space but has no box.
                        enabled: verseRow.index > 0 && !verseRow.modelData.continued
                        indicator.visible: !verseRow.modelData.continued
                        checked: verseRow.modelData.startsSlide
                        focusPolicy: Qt.NoFocus
                        ToolTip.visible: hovered && enabled
                        ToolTip.text: checked ? "Join the slide before" : "Start a slide here"
                        onClicked: {
                            view.readingSession.setSlideStart(verseRow.modelData.id, checked)
                            checked = Qt.binding(() => verseRow.modelData.startsSlide)   // what was saved
                        }
                    }
                    Label {
                        Layout.preferredWidth: 36
                        text: verseRow.modelData.number
                        font: Theme.fontMonoCaption
                        color: verseRow.modelData.moved ? Theme.accent : Theme.textTertiary
                    }
                    Label {
                        Layout.fillWidth: true
                        text: verseRow.modelData.text
                        wrapMode: Text.WordWrap
                        color: Theme.textPrimary
                    }
                }
            }
        }
    }
}
