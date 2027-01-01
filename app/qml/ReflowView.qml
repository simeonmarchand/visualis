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

    // Saves the typing after a pause, or holds it while the song is live (#581).
    readonly property ReflowTyping typing: ReflowTyping {
        session: view.session
        document: lyricsArea.textDocument
        onTextReset: {
            view._settingText = true
            lyricsArea.text = text()
            view._settingText = false
        }
    }
    property bool _settingText: false

    function commitPending() {
        typing.settle()
        view.session.flush()
    }

    // Typing on another slide, or after the text loses focus, is a separate undo step (#404). A key of ""
    // means text that isn't applied yet, such as a new slide that the operator is typing. The pause applies
    // it, and the step ends when the key changes to that slide's key.
    onCursorKeyChanged: if (cursorKey !== "") view.typing.endTypingStep()

    Shortcut {
        sequences: ["Ctrl+Return", "Ctrl+Enter"]
        autoRepeat: false
        enabled: view.visible && !view.showsReading && OpenDialogs.count === 0
        onActivated: view.typing.apply()
    }

    // The slide the text cursor is on (#185). The preview shows it; nothing goes live.
    // Through `groups` too, so it's found again once a typing pause applies the text: a new
    // group has a slide then.
    readonly property string cursorKey: view.session.groups.length > 0
        ? view.session.slideKeyAt(lyricsArea.text, lyricsArea.cursorPosition) : ""

    // Which slide of the song, and of the reading, is live (#578).
    LiveDocument {
        id: songLive
        documentId: view.session.documentId
        slides: songPreview.slides
    }
    LiveDocument {
        id: readingLive
        documentId: view.readingSession.documentId
        slides: view.readingSession.previewSlides
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: Theme.sm
        visible: view.session.loaded && !view.showsReading

        // This is at least as tall as the bar and its buttons, so the text below doesn't move when they show or hide.
        RowLayout {
            Layout.fillWidth: true
            Layout.minimumHeight: Math.max(songBar.implicitHeight, applyButton.implicitHeight)
            spacing: Theme.sm
            Label {
                Layout.fillWidth: true
                Layout.preferredWidth: 0   // in a narrow window, the bar keeps its width
                text: view.session.title
                font: Theme.fontTitle
                elide: Text.ElideRight
            }
            OnScreenBar {
                id: songBar
                objectName: "reflowOnScreenBar"
                live: songLive.live
                // While typing is held (#581), this says so instead. The LIVE marks still show.
                text: view.typing.held ? view.typing.summary : live ? LiveMark.sentence : ""
                warns: view.typing.held
                detail: view.typing.message
                Layout.fillWidth: true
                Layout.maximumWidth: implicitWidth
            }
            VButton {
                objectName: "discardTyping"
                visible: view.typing.held
                text: "Discard"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: view.typing.discard()
            }
            VButton {
                id: applyButton
                objectName: "applyTyping"
                visible: view.typing.held
                text: "Apply"
                variant: "primary"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: view.typing.apply()
                VTooltip {
                    visible: applyButton.hovered
                    text: "Save, and show it to the audience (⌘Return)"
                }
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
            text: [view.problems, view.typing.problem].filter(s => s !== "").join("\n")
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
                    // Always reserved for the live mark, so the mark never changes how the lines wrap.
                    rightPadding: Theme.md + liveMetrics.implicitWidth + Theme.sm
                    background: Rectangle {
                        color: Theme.bgSurface
                        radius: Theme.radiusSm
                        border.color: lyricsArea.activeFocus ? Theme.accent : Theme.borderDefault
                    }
                    onTextChanged: if (activeFocus && !view._settingText) view.typing.typed(text)
                    FieldFocus.onActiveChanged: if (!FieldFocus.active) view.typing.endTypingStep()

                    // The live slide's mark, beside the first line of its block (#578). It is drawn over the text,
                    // not inserted in it, so the text, the caret and the scroll position don't change.
                    LiveBadge {
                        objectName: "reflowLive"
                        readonly property string key: songPreview.slides[songLive.row]?.key ?? ""
                        // Depends on `groups` too, as cursorKey does, so it updates after a typing pause applies the text.
                        readonly property int start: view.visible && view.session.groups.length > 0
                            ? view.session.slideStart(lyricsArea.text, key) : -1
                        // Re-evaluated when the line wrapping changes.
                        readonly property rect line: start >= 0 && lyricsArea.contentHeight > 0 && lyricsArea.width > 0
                            ? lyricsArea.positionToRectangle(start) : Qt.rect(0, 0, 0, 0)
                        visible: start >= 0
                        x: lyricsArea.width - width - Theme.md
                        y: Math.round(line.y + (line.height - height) / 2)
                    }
                    // Never shown. It is as wide as the widest mark.
                    VBadge {
                        id: liveMetrics
                        visible: false
                        text: LiveMark.longestText
                    }

                    TextMenuTarget {
                        anchors.fill: parent
                        key: "reflowText"
                        editor: lyricsArea
                        menu: TextMenu {
                            objectName: "reflowTextMenu"
                            editor: lyricsArea
                            undoes: false   // the menu bar's Undo also steps back through the song
                        }
                    }
                }
            }

            SongPreview {
                id: songPreview
                objectName: "reflowPreview"
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredWidth: 1
                slides: view.session.groupSlides   // each group once, as the text has them, without held typing
                currentKey: view.cursorKey
                liveRow: songLive.row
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
                live: readingLive.live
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

            // The right-click menu of a verse and of the space below the verses (#571).
            VMenu {
                id: breaksMenu
                objectName: "readingBreaksMenu"
                property var verse: null   // as the list's model has it, or null for the space
                function forVerse(modelData: var): VMenu {
                    verse = modelData
                    return breaksMenu
                }
                VMenuItem {
                    objectName: "moveBreakItem"
                    text: breaksMenu.verse?.startsSlide ? "Join the Slide Before" : "Start a Slide Here"
                    offered: breaksMenu.verse !== null
                    onTriggered: view.readingSession.setSlideStart(breaksMenu.verse.id, !breaksMenu.verse.startsSlide)
                }
                VMenuSeparator {}
                VMenuItem {
                    objectName: "resetBreaksItem"
                    text: "Reset Breaks"
                    enabled: view.readingSession.breaksMoved
                    onTriggered: view.readingSession.resetBreaks()
                }
            }
            MenuTarget {
                parent: verseList
                anchors.fill: parent
                z: -1
                key: "space:verses"
                menuFor: () => breaksMenu.forVerse(null)
            }

            delegate: ColumnLayout {
                id: verseRow
                required property var modelData
                required property int index
                // This is the slide that this verse starts, if it starts one.
                readonly property var startedSlide: modelData.startsSlide ? view.readingSession.previewSlides[modelData.slide] : undefined
                property slideContent blank
                // The first verse always starts the first slide, and a break can't go inside a verse.
                readonly property bool canMoveBreak: index > 0 && !modelData.continued
                width: ListView.view.width
                spacing: 2

                Label {
                    visible: verseRow.modelData.startsSlide
                    Layout.topMargin: verseRow.index > 0 ? Theme.sm : 0
                    text: "Slide " + (verseRow.modelData.slide + 1)
                    font: Theme.fontSection
                    color: Theme.textSecondary

                    // Beside the text and outside the layout, so the verses don't move (#578).
                    LiveBadge {
                        id: verseSlideLive
                        objectName: "verseSlideLive"
                        visible: verseRow.modelData.startsSlide && verseRow.modelData.slide === readingLive.row
                        anchors.left: parent.right
                        anchors.leftMargin: Theme.sm
                        anchors.verticalCenter: parent.verticalCenter
                        height: 18
                    }
                    CutTextBadge {
                        objectName: "cutTextBadge"
                        anchors.left: verseSlideLive.visible ? verseSlideLive.right : parent.right
                        anchors.leftMargin: Theme.sm
                        anchors.verticalCenter: parent.verticalCenter
                        content: verseRow.startedSlide?.content ?? verseRow.blank
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.sm

                    VCheckBox {
                        objectName: "verseBreak_" + verseRow.modelData.id + (verseRow.modelData.continued ? "_continued" : "")
                        // The later part of a cut verse keeps the space but has no box.
                        enabled: verseRow.canMoveBreak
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

                        // This covers the whole line. It is in the label because the row would lay it out.
                        MenuTarget {
                            x: -parent.x
                            width: verseRow.width
                            height: parent.height
                            key: "verse:" + verseRow.modelData.id + (verseRow.modelData.continued ? "_continued" : "")
                            menuFor: () => breaksMenu.forVerse(verseRow.canMoveBreak ? verseRow.modelData : null)
                        }
                    }
                }
            }
        }
    }
}
