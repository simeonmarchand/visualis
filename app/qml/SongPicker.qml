pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Picks a library song for the service's "Add song" button (#341). The song goes after the
// selected item, or at the end. It has its own search, because the sidebar's filter also filters
// the service's items. Return or a click adds the highlighted song and closes the picker.
VDialog {
    id: picker
    objectName: "songPicker"
    title: "Add Song"
    iconName: "music"
    implicitHeight: 480
    squeezedHeight: 280

    // {id, title} for the songs matching the search.
    property var songs: []

    function refresh() {
        picker.songs = SongLibrary.songsMatching(searchField.text)
        list.currentIndex = picker.songs.length > 0 ? 0 : -1
    }

    // A song deleted since the list was read isn't added; the list then drops it.
    function add(index: int) {
        const song = picker.songs[index]
        if (!song)
            return
        if (ServiceList.addSong(song.id))
            picker.close()
        else
            picker.refresh()
    }

    onOpened: {
        searchField.text = ""
        picker.refresh()
        searchField.forceActiveFocus()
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
                anchors.fill: parent
                anchors.margins: Theme.xs
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: picker.songs
                ScrollBar.vertical: VScrollBar {}

                delegate: ItemDelegate {
                    id: row
                    required property var modelData
                    required property int index
                    objectName: "songPickerRow" + index

                    width: list.width
                    height: 31
                    padding: 0
                    hoverEnabled: true
                    highlighted: ListView.isCurrentItem
                    focusPolicy: Qt.NoFocus   // the search field keeps the keys
                    onClicked: picker.add(row.index)

                    contentItem: RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.md
                        anchors.rightMargin: Theme.md
                        spacing: Theme.sm

                        VIcon {
                            name: "music"
                            size: 14
                            color: row.highlighted ? Theme.accent : Theme.textTertiary
                            Layout.alignment: Qt.AlignVCenter
                        }

                        Text {
                            Layout.fillWidth: true
                            text: row.modelData.title
                            font: Theme.fontBody
                            color: row.highlighted || row.hovered ? Theme.textPrimary : Theme.textSecondary
                            elide: Text.ElideRight
                            verticalAlignment: Text.AlignVCenter
                        }
                    }

                    background: VListRowBackground {
                        selected: row.highlighted
                        hovered: row.hovered
                        down: row.down
                    }
                }

                Label {
                    anchors.centerIn: parent
                    width: parent.width - Theme.lg * 2
                    visible: list.count === 0
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.WordWrap
                    font: Theme.fontCaption
                    color: Theme.textSecondary
                    text: searchField.text !== "" ? "No songs match." : "The library has no songs yet."
                }
            }
        }
    }
}
