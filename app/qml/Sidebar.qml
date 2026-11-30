pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The left rail: the sources (library and services), the library tab's songs or media, and
// the open service's items.
SplitView {
    id: leftRail
    orientation: Qt.Vertical

    readonly property bool dialogOpen: songList.dialogOpen || mediaPane.dialogOpen || servicePane.dialogOpen

    handle: VSplitHandle {
        splitOrientation: Qt.Vertical
    }

    SourceList {
        id: sourceList
        SplitView.preferredHeight: 190
        SplitView.minimumHeight: 120
        onServiceMenuRequested: serviceId => servicePane.popupServiceMenu(serviceId)
        onNewServiceRequested: servicePane.newService()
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
                title: "Service"
                iconName: "list"
            }

            ServicePane {
                id: servicePane
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }
}
