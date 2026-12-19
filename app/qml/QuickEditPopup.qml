pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Quick Edit's editor (#530): a slide's text in a box over its tile, from Show mode's slide menu.
// Done or Command-Return saves it through setSlideText. Escape and Cancel drop the typing. A click
// outside doesn't close it, so typing is only dropped when the operator chooses to drop it, and a
// save that fails keeps it open.
Popup {
    id: popup
    objectName: "showSlideQuickEdit"

    // Edit's song session, which holds the slide.
    required property SongEditor session

    property string songId: ""
    property string slideKey: ""
    property string failure: ""

    // Opens over `source`, the tile or row that was right-clicked.
    function openFor(songId: string, slideKey: string, source: Item) {
        popup.songId = songId
        popup.slideKey = slideKey
        popup.failure = ""
        quickText.text = popup.session.slideText(slideKey)
        const area = Overlay.overlay
        const margin = Theme.md
        popup.width = Math.min(Math.max(source.width, 320), area.width - 2 * margin)
        const at = source.mapToItem(area, 0, 0)
        popup.x = Math.max(margin, Math.min(at.x, area.width - popup.width - margin))
        popup.y = Math.max(margin, Math.min(at.y, area.height - popup.implicitHeight - margin))
        popup.open()
    }

    function save() {
        // Edit may have opened another song meanwhile, whose slide the key would name.
        if (popup.session.songId !== popup.songId)
            popup.failure = "The song was closed, so this text wasn't saved."
        else if (popup.session.setSlideText(popup.slideKey, quickText.text))
            popup.close()
        else
            popup.failure = popup.session.error !== "" ? popup.session.error : "Couldn't save the text."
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
