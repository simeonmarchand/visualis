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

    property int tab: 0   // 0 Songs, 1 Media, 2 Services
    // Services shows the open service's items rather than the list. Other tabs leave it, so
    // coming back to Services comes back to the service.
    property bool drilledIn: false
    // A service is live but the column isn't showing its items: the Services tab says so.
    readonly property bool liveElsewhere: LiveState.liveServiceId !== ""
        && !(tab === 2 && drilledIn && ServiceList.openId === LiveState.liveServiceId)

    signal songPicked()   // as SongListPane's
    signal planningCenterSettingsRequested()   // as ServicePane's

    component SidebarTab: AbstractButton {
        id: sidebarTab
        required property int index
        readonly property bool current: leftRail.tab === index
        default property alias trailing: trailingRow.data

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
        onClicked: leftRail.tab = index

        background: Rectangle {
            radius: Theme.radiusSm
            color: sidebarTab.current ? Theme.bgSurfaceHover : "transparent"
            border.width: sidebarTab.current ? 1 : 0
            border.color: Theme.borderDefault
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
                    index: 0
                    text: "Songs"
                }
                SidebarTab {
                    objectName: "mediaTab"
                    index: 1
                    text: "Media"
                }
                SidebarTab {
                    id: servicesTab
                    objectName: "servicesTab"
                    index: 2
                    text: "Services"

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

            // A song or media dragged onto the Services tab springs it open to the open service,
            // to be dropped where it goes (#263).
            DropArea {
                parent: servicesTab
                anchors.fill: parent
                keys: ["application/x-visualis-song", "application/x-visualis-media"]
                onEntered: leftRail.showOpenService()
            }
        }
    }

    // The pages lie on top of each other, the current one on top.
    Item {
        Layout.fillWidth: true
        Layout.fillHeight: true

        Rectangle {
            anchors.fill: parent
            color: Theme.bgPanel
            visible: leftRail.tab === 0 || songList.dragging
            z: visible ? 1 : 0

            SongListPane {
                id: songList
                anchors.fill: parent
                onSongPicked: leftRail.songPicked()
            }
        }

        Rectangle {
            anchors.fill: parent
            color: Theme.bgPanel
            visible: leftRail.tab === 1 || mediaPane.dragging
            z: visible ? 1 : 0

            MediaPane {
                id: mediaPane
                anchors.fill: parent
            }
        }

        Rectangle {
            anchors.fill: parent
            color: Theme.bgPanel
            visible: leftRail.tab === 2
            z: visible ? 1 : 0

            SourceList {
                anchors.fill: parent
                visible: !leftRail.drilledIn
                onServiceMenuRequested: serviceId => servicePane.popupServiceMenu(serviceId)
                onNewServiceRequested: servicePane.popupNewServiceMenu()
                // The open service's own row opens nothing new, so it drills in here.
                onServiceClicked: serviceId => {
                    ServiceList.openService(serviceId)
                    if (ServiceList.openId === serviceId)
                        leftRail.drilledIn = true
                }
            }

            ColumnLayout {
                anchors.fill: parent
                visible: leftRail.drilledIn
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
            placeholderText: leftRail.tab === 0 ? "Filter songs"
                : leftRail.tab === 1 ? "Filter media"
                : leftRail.drilledIn ? "Filter items"
                : "Filter songs, media and items"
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
        leftRail.drilledIn = false
        leftRail.showOpenService()
    }

    function showOpenService() {
        if (ServiceList.openId === "")
            return
        leftRail.tab = 2
        leftRail.drilledIn = true
    }
    Component.onCompleted: followOpenService()
    Connections {
        target: ServiceList
        function onServiceChanged() {
            leftRail.followOpenService()
        }
    }

    // The live service, in one click. Already open, it isn't opened again, so it keeps its
    // selection.
    function showLiveService() {
        if (ServiceList.openId !== LiveState.liveServiceId)
            ServiceList.openService(LiveState.liveServiceId)
        if (ServiceList.openId === LiveState.liveServiceId)
            leftRail.showOpenService()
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
