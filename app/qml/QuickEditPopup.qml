pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Quick Edit's editor (#530). Show mode's slide menu opens it as a text box over the slide's tile,
// holding the slide's text. Done or Command-Return saves the text through setSlideText. Escape and
// Cancel discard the typing. A click outside doesn't close the popup, so the operator's typing is
// discarded only when the operator chooses. A failed save also keeps the popup open.
Popup {
    id: popup
    objectName: "showSlideQuickEdit"

    // Edit's song session, which holds the slide.
    required property SongEditor session

    property string songId: ""
    property string slideKey: ""
    property string failure: ""
    property string loadedText: ""   // the slide's text when the box opened

    // Opens over `source`, the tile or row that was right-clicked.
    function openFor(songId: string, slideKey: string, source: Item) {
        popup.songId = songId
        popup.slideKey = slideKey
        popup.failure = ""
        popup.loadedText = popup.session.slideText(slideKey)
        quickText.text = popup.loadedText
        const area = Overlay.overlay
        const margin = Theme.md
        popup.width = Math.min(Math.max(source.width, 320), area.width - 2 * margin)
        const at = source.mapToItem(area, 0, 0)
        popup.x = Math.max(margin, Math.min(at.x, area.width - popup.width - margin))
        popup.y = Math.max(margin, Math.min(at.y, area.height - popup.implicitHeight - margin))
        popup.open()
    }

    // Returns whether the session took the text. A busy library takes it and saves it when it can;
    // the box then stays open and says so.
    function save(): bool {
        // Edit may have opened another song since the popup opened. The key would then name a slide
        // in that song.
        if (popup.session.songId !== popup.songId) {
            popup.failure = "The song was closed, so this text wasn't saved."
            return false
        }
        const errorBefore = popup.session.error
        if (!popup.session.setSlideText(popup.slideKey, quickText.text)) {
            // A slide that's gone is refused without a new error, so an earlier one isn't the reason.
            const error = popup.session.error
            popup.failure = error !== "" && error !== errorBefore ? error : "Couldn't save the text."
            return false
        }
        popup.failure = popup.session.error
        if (popup.failure === "")
            popup.close()
        return true
    }

    // Saves the typing before the app quits (Main calls each view's commitPending), and logs it if
    // the session couldn't take it.
    function commitPending() {
        if (popup.opened && quickText.text !== popup.loadedText && !popup.save())
            console.warn("Quick Edit's text for slide " + popup.slideKey + " of song " + popup.songId
                         + " wasn't saved (" + popup.failure + "): " + quickText.text)
    }

    parent: Overlay.overlay
    modal: true
    closePolicy: Popup.CloseOnEscape
    padding: Theme.sm
    onOpened: quickText.forceActiveFocus()

    CountsAsOpen { open: popup.visible }

    Overlay.modal: Rectangle {
        color: Theme.scrim
    }

    background: Rectangle {
        radius: Theme.radiusLg
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault
    }

    contentItem: ColumnLayout {
        spacing: Theme.sm

        ScrollView {
            Layout.fillWidth: true
            Layout.preferredHeight: 140
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical: VScrollBar {}

            TextArea {
                id: quickText
                objectName: "showSlideQuickEditText"
                font: Theme.fontBody
                color: Theme.textPrimary
                selectionColor: Theme.accentMuted
                selectedTextColor: Theme.textPrimary
                selectByMouse: true
                wrapMode: TextArea.Wrap
                Keys.onPressed: event => {
                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                            && (event.modifiers & Qt.ControlModifier)) {
                        event.accepted = true
                        popup.save()
                    }
                }
                background: Rectangle {
                    radius: Theme.radiusSm
                    color: Theme.bgPanel
                    border.width: quickText.activeFocus ? 1.5 : 1
                    border.color: quickText.activeFocus ? Theme.accent : Theme.borderDefault
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: popup.failure !== ""
            text: popup.failure
            font: Theme.fontCaption
            color: Theme.danger
            wrapMode: Text.WordWrap
        }

        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            VButton {
                objectName: "showSlideQuickEditCancel"
                text: "Cancel"
                variant: "secondary"
                compact: true
                onClicked: popup.close()
            }
            VButton {
                objectName: "showSlideQuickEditDone"
                text: "Done"
                compact: true
                onClicked: popup.save()
            }
        }
    }
}
