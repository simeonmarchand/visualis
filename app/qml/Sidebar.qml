pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The left rail: the sources (library and services), the library tab's songs or media, the
// open service's items, and one filter for all three.
ColumnLayout {
    id: leftRail
    spacing: 0

    readonly property bool dialogOpen: songList.dialogOpen || mediaPane.dialogOpen || servicePane.dialogOpen
    property alias mediaClicksGoLive: mediaPane.clicksGoLive

    signal songPicked()   // as SongListPane's
    signal planningCenterSettingsRequested()   // as ServicePane's

    SplitView {
        orientation: Qt.Vertical
        Layout.fillWidth: true
        Layout.fillHeight: true

        handle: VSplitHandle {
            splitOrientation: Qt.Vertical
        }

        SourceList {
            id: sourceList
            SplitView.preferredHeight: 190
            SplitView.minimumHeight: 120
            onServiceMenuRequested: serviceId => servicePane.popupServiceMenu(serviceId)
            onNewServiceRequested: servicePane.popupNewServiceMenu()
        }

        // The library tab's songs or media, beside the service so media can be dragged onto it.
        Rectangle {
            color: Theme.bgPanel
            SplitView.preferredHeight: 200
            SplitView.minimumHeight: 140

            StackLayout {
                anchors.fill: parent
                currentIndex: sourceList.libraryTab

                SongListPane {
                    id: songList
                    onSongPicked: leftRail.songPicked()
                }
                MediaPane {
                    id: mediaPane
                }
            }
        }

        // Bottom Pane — Service
        Rectangle {
            color: Theme.bgPanel
            SplitView.fillHeight: true
            SplitView.minimumHeight: 220

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                VSectionHeader {
                    Layout.fillWidth: true
                    title: ServiceList.openTitle !== "" ? ServiceList.openTitle : "Service"
                    iconName: "list"
                }

                ServicePane {
                    id: servicePane
                    onPlanningCenterSettingsRequested: leftRail.planningCenterSettingsRequested()
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    itemFilter: filterField.text
                }
            }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: filterField.implicitHeight + Theme.sm * 2
        color: Theme.bgPanel

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 1
            color: Theme.borderSubtle
        }

        VSearchField {
            id: filterField
            objectName: "songSearch"   // the name tests have always found the song search by
            anchors.fill: parent
            anchors.margins: Theme.sm
            placeholderText: "Filter songs, media and items"
            text: SongLibrary.search
            onTextEdited: leftRail.setFilter(text)
            onCleared: leftRail.setFilter("")
        }
    }

    function importFromPlanningCenter() {
        servicePane.importFromPlanningCenter()
    }

    function setFilter(text: string) {
        SongLibrary.search = text
        MediaLibrary.search = text
    }

    // The background picker searches the media pane's text (MediaLibrary.search), so what
    // it types is the filter too. Only a new search counts: assetsChanged also means an import.
    property string mediaSearchSeen: ""
    Connections {
        target: MediaLibrary
        function onAssetsChanged() {
            if (MediaLibrary.search === leftRail.mediaSearchSeen)
                return
            leftRail.mediaSearchSeen = MediaLibrary.search
            SongLibrary.search = MediaLibrary.search
        }
    }
}
