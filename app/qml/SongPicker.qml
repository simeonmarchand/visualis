pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Picks a library song for the service's "Add song" button (#341). The song goes after the
// selected item, or at the end if no item is selected. The picker has its own search because
// the sidebar's filter also filters the service's items. Return, a double-click or Add adds the
// highlighted song and closes the picker.
VDialog {
    id: picker
    objectName: "songPicker"
    title: "Add Song"
    iconName: "music"
    implicitHeight: 480
    squeezedHeight: 280

    // Holds {id, title} for each song that matches the search.
    property var songs: []
    // The last add was refused. ServiceList.report gives the reason, and the picker stays open
    // to show it.
    property bool refused: false
    // The service that was open when the picker opened.
    property string forService: ""

    // Keeps the highlight on the same song when the list refreshes while the operator chooses,
    // such as after an import or a refused add. Return then can't add a different song. If the
    // song is gone, the highlight moves to the first song.
    function refresh() {
        const highlighted = picker.songs[list.currentIndex]?.id
        picker.songs = SongLibrary.songsMatching(searchField.text)
        const kept = picker.songs.findIndex(s => s.id === highlighted)
        list.currentIndex = kept >= 0 ? kept : (picker.songs.length > 0 ? 0 : -1)
    }

    // If ServiceList refuses an add because the song was deleted or the library is busy, the
    // picker stays open and shows the reason. A deleted song drops out of the list.
    function add(index: int) {
        const song = picker.songs[index]
        if (!song)
            return
        picker.refused = !ServiceList.addSong(song.id)
        if (picker.refused)
            picker.refresh()
        else
            picker.close()
    }

    onOpened: {
        picker.forService = ServiceList.openId
        picker.refused = false
        searchField.text = ""
        list.currentIndex = -1   // a new search starts at the first song
        picker.refresh()
        searchField.forceActiveFocus()
    }

    // Closes when another service opens (another library opened) or the service closes (it was
    // deleted), so a song can't go into a service the picker wasn't opened for.
    Connections {
        target: ServiceList
        function onServiceChanged() {
            if (ServiceList.openId !== picker.forService)
                picker.close()
        }
    }

    Connections {
        target: SongLibrary
        function onStoredSongsChanged() {
            if (picker.visible)
                picker.refresh()
        }
    }

    contentItem: ColumnLayout {
        spacing: Theme.md

        VSearchField {
            id: searchField
            objectName: "songPickerSearch"
            Layout.fillWidth: true
            placeholderText: "Search songs"
            onTextChanged: picker.refresh()
            onAccepted: picker.add(list.currentIndex)
            Keys.onDownPressed: list.incrementCurrentIndex()
            Keys.onUpPressed: list.decrementCurrentIndex()
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Theme.radiusMd
            color: Theme.bgPanel
            border.width: 1
            border.color: Theme.borderSubtle

            ListView {
                id: list
                objectName: "songPickerList"
                anchors.fill: parent
                anchors.margins: Theme.xs
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: picker.songs
                ScrollBar.vertical: VScrollBar {}

                delegate: SongRow {
                    id: row
                    objectName: "songPickerRow" + row.index
                    width: list.width
                    selected: ListView.isCurrentItem
                    // A click only highlights. If it added, the picker would close at once and a
                    // double-click's second click would land on what's under it, such as a slide.
                    onClicked: list.currentIndex = row.index
                    onDoubleClicked: picker.add(row.index)
                }

                Label {
                    anchors.centerIn: parent
                    width: parent.width - Theme.lg * 2
                    visible: list.count === 0
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    font: Theme.fontCaption
                    color: Theme.textSecondary
                    text: SongLibrary.error !== "" ? SongLibrary.error
                          : searchField.text !== "" ? "No songs match." : "The library has no songs yet."
                }
            }
        }

        Label {
            objectName: "songPickerReport"
            Layout.fillWidth: true
            visible: picker.refused && text !== ""
            text: ServiceList.report
            wrapMode: Text.WordWrap
            font: Theme.fontCaption
            color: Theme.textSecondary
        }
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            onClicked: picker.close()
        }

        Item { Layout.fillWidth: true }

        VButton {
            objectName: "songPickerAdd"
            text: "Add"
            iconName: "plus"
            variant: "primary"
            enabled: list.currentIndex >= 0
            onClicked: picker.add(list.currentIndex)
        }
    }
}
