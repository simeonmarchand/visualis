pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The left column (#263): tabs for Songs, Media and Services, and the chosen one at full
// height. Services lists every service; a click on one drills in to its items. One filter at
// the bottom filters what the column shows.
ColumnLayout {
    id: leftRail
    spacing: 0

    readonly property bool dialogOpen: songList.dialogOpen || mediaPane.dialogOpen || servicePane.dialogOpen
    property alias mediaClicksGoLive: mediaPane.clicksGoLive

    property string tab: "songs"   // "songs", "media" or "services"
    // Services shows the open service's items rather than the list. Other tabs leave it, so
    // coming back to Services comes back to the service.
    property bool drilledIn: false
    // What the column shows: "songs", "media", "services" (the list) or "service" (its items).
    readonly property string page: tab === "services" && drilledIn ? "service" : tab
    // A service is live but the column isn't showing its items: the Services tab says so.
    readonly property bool liveElsewhere: LiveState.liveServiceId !== ""
        && !(page === "service" && ServiceList.openId === LiveState.liveServiceId)

    signal songPicked()   // as SongListPane's
    signal planningCenterSettingsRequested()   // as ServicePane's

    component SidebarTab: AbstractButton {
        id: sidebarTab
        required property string name   // the tab it shows
        readonly property bool current: leftRail.tab === name
        default property alias trailing: trailingRow.data
        // Something dragged from the library over the tab (#263); only tabs that set it hear.
        property bool hearsLibraryDrags: false
        signal libraryDragEntered()

        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        Layout.fillWidth: true
        Layout.fillHeight: true
        topPadding: 0
        bottomPadding: 0
        leftPadding: Theme.xs
        rightPadding: Theme.xs

        // Out of the filter, so the keys drive the output again, as a click on a song does.
        onPressed: leftRail.forceActiveFocus()
        onClicked: leftRail.tab = name

        background: Rectangle {
            radius: Theme.radiusSm
            color: sidebarTab.current ? Theme.bgSurfaceHover : "transparent"
            border.width: sidebarTab.current ? 1 : 0
            border.color: Theme.borderDefault

            DropArea {
                anchors.fill: parent
                enabled: sidebarTab.hearsLibraryDrags
                keys: ["application/x-visualis-library-item"]   // LibraryDrag's
                onEntered: sidebarTab.libraryDragEntered()
            }
        }

        contentItem: RowLayout {
            spacing: Theme.xs

            Item { Layout.fillWidth: true }

            Text {
                text: sidebarTab.text
                font: Theme.fontBodyMedium
                color: sidebarTab.current || sidebarTab.hovered ? Theme.textPrimary : Theme.textSecondary
            }

            RowLayout {
                id: trailingRow
                spacing: 0
            }

            Item { Layout.fillWidth: true }
        }
    }

    Rectangle {
        Layout.fillWidth: true
        implicitHeight: 30 + Theme.sm * 2
        color: Theme.bgPanel

        Rectangle {
            anchors.fill: parent
            anchors.margins: Theme.sm
            radius: Theme.radiusMd
            color: Theme.bgWindow
            border.width: 1
            border.color: Theme.borderSubtle

            RowLayout {
                anchors.fill: parent
                anchors.margins: 2
                spacing: 0

                SidebarTab {
                    objectName: "songsTab"
                    name: "songs"
                    text: "Songs"
                }
                SidebarTab {
                    objectName: "mediaTab"
                    name: "media"
                    text: "Media"
                }
                SidebarTab {
                    objectName: "servicesTab"
                    name: "services"
                    text: "Services"
                    // It springs open to the open service, to be dropped where it goes.
                    hearsLibraryDrags: true
                    onLibraryDragEntered: leftRail.showOpenService()

                    AbstractButton {
                        id: liveDot
                        objectName: "goToLiveService"
                        visible: leftRail.liveElsewhere
                        hoverEnabled: true
                        focusPolicy: Qt.NoFocus
                        implicitWidth: 16
                        implicitHeight: 16
                        onPressed: leftRail.forceActiveFocus()
                        onClicked: leftRail.showLiveService()

                        background: Item {}
                        contentItem: Item {
                            Rectangle {
                                anchors.centerIn: parent
                                width: 8
                                height: 8
                                radius: Theme.radiusPill
                                color: Theme.live
                            }
                        }

                        VTooltip {
                            visible: liveDot.hovered
                            text: "A service is live. Click to show it."
                        }
                    }
                }
            }
        }
    }

    // The pages lie on top of each other, the current tab's on top. Only the current one shows,
    // but a page a drag started in stays beneath until the drop, since hiding it would cancel
    // the drag.
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true

        Rectangle {
            anchors.fill: parent
            color: Theme.bgPanel
            visible: leftRail.tab === "songs" || songList.dragging
            z: leftRail.tab === "songs" ? 1 : 0

            SongListPane {
                id: songList
                anchors.fill: parent
                onSongPicked: leftRail.songPicked()
            }
        }

        Rectangle {
            anchors.fill: parent
            color: Theme.bgPanel
            visible: leftRail.tab === "media" || mediaPane.dragging
            z: leftRail.tab === "media" ? 1 : 0

            MediaPane {
                id: mediaPane
                anchors.fill: parent
            }
        }

        Rectangle {
            anchors.fill: parent
            color: Theme.bgPanel
            visible: leftRail.tab === "services"
            z: leftRail.tab === "services" ? 1 : 0

            SourceList {
                anchors.fill: parent
                visible: leftRail.page === "services"
                onServiceMenuRequested: serviceId => servicePane.popupServiceMenu(serviceId)
                onNewServiceRequested: servicePane.popupNewServiceMenu()
                onServiceClicked: serviceId => leftRail.showService(serviceId)
            }

            ColumnLayout {
                anchors.fill: parent
                visible: leftRail.page === "service"
                spacing: 0

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 34
                    color: Theme.bgPanel

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: Theme.xs
                        anchors.rightMargin: Theme.sm
                        spacing: Theme.xs

                        VButton {
                            objectName: "drillBack"
                            text: "Services"
                            iconName: "chevron-left"
                            variant: "ghost"
                            compact: true
                            focusPolicy: Qt.NoFocus
                            onPressed: leftRail.forceActiveFocus()
                            // The service stays open: it's where "Add to service" adds.
                            onClicked: leftRail.drilledIn = false
                        }

                        Text {
                            objectName: "drillTitle"
                            Layout.fillWidth: true
                            text: ServiceList.openTitle
                            font: Theme.fontBodyMedium
                            color: Theme.textPrimary
                            elide: Text.ElideRight
                        }

                        VIconButton {
                            objectName: "drillMenu"
                            iconName: "more-horizontal"
                            iconSize: 14
                            compact: true
                            focusPolicy: Qt.NoFocus
                            tooltipText: "Service options"
                            onClicked: servicePane.popupServiceMenu(ServiceList.openId)
                        }
                    }

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        height: 1
                        color: Theme.borderSubtle
                    }
                }

                ServicePane {
                    id: servicePane
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    onPlanningCenterSettingsRequested: leftRail.planningCenterSettingsRequested()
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
            // The services list isn't filtered, so it keeps the field's general placeholder.
            placeholderText: ({
                songs: "Filter songs",
                media: "Filter media",
                service: "Filter items",
                services: "Filter songs, media and items"
            })[leftRail.page]
            text: SongLibrary.search
            onTextEdited: leftRail.setFilter(text)
            onCleared: leftRail.setFilter("")
        }
    }

    // Opening a service, from anywhere, shows its items (#263). serviceChanged comes with every
    // edit too, so only a change of service counts: an edit mustn't pull the operator off
    // another tab.
    property string seenOpenId: ""
    function followOpenService() {
        if (ServiceList.openId === leftRail.seenOpenId)
            return
        leftRail.seenOpenId = ServiceList.openId
        leftRail.drilledIn = ServiceList.openId !== ""
        if (leftRail.drilledIn)
            leftRail.tab = "services"
    }

    function showOpenService() {
        if (ServiceList.openId === "")
            return
        leftRail.tab = "services"
        leftRail.drilledIn = true
    }
    Component.onCompleted: followOpenService()
    Connections {
        target: ServiceList
        function onServiceChanged() {
            leftRail.followOpenService()
        }
    }

    // Shows service `id`'s items. Already open, it isn't opened again, so it keeps its
    // selection.
    function showService(id: string) {
        if (ServiceList.openId !== id)
            ServiceList.openService(id)
        if (ServiceList.openId === id)
            leftRail.showOpenService()
    }

    // The live service, in one click.
    function showLiveService() {
        leftRail.showService(LiveState.liveServiceId)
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
