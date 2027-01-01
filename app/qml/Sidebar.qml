pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The left column (#263). It has tabs for Songs, Media and Services and shows the chosen tab
// at full height. The Services tab lists every service, and clicking a service shows its
// items. One filter field at the bottom filters what the column shows.
ColumnLayout {
    id: leftRail
    spacing: 0

    required property ItemMenus itemMenus   // as ServicePane's
    property alias mediaClicksGoLive: mediaPane.clicksGoLive

    property string tab: "songs"   // "songs", "media" or "services"
    // What the Media tab shows (#491). The value is "media" for images and videos, or
    // "presentations".
    property string mediaKind: "media"
    // The Services tab shows the open service's items instead of the list. Switching to another
    // tab keeps this state, so returning to Services shows the service again.
    property bool drilledIn: false
    // What the column shows: "songs", "media", "services" for the list, or "service" for its items.
    readonly property string page: tab === "services" && drilledIn ? "service" : tab
    // A service is live but the column isn't showing its items. The Services tab indicates this.
    // A deleted service stays LiveState's until something else goes live, so it must still exist.
    readonly property bool liveElsewhere: LiveState.liveServiceId !== ""
        && !(page === "service" && ServiceList.openId === LiveState.liveServiceId)
        && ServiceList.services.some(s => s.id === LiveState.liveServiceId)

    signal songPicked()   // as SongListPane's
    signal songDeleteAccepted(string songId)   // as SongListPane's
    signal songCreated(string songId)          // as SongListPane's
    signal serviceCreated()                    // as ServicePane's
    signal planningCenterSettingsRequested()   // as ServicePane's
    signal preserviceCheckRequested()          // as ServicePane's
    // The Export… in a service's, song's or presentation's menu (#430). `kind` is an ExportItem.Kind.
    signal exportRequested(int kind, string itemId, string title)
    // The "Export Slides as Images…" entry in the same menus (#606). `kind` is an ExportItem.Kind.
    signal slidesExportRequested(int kind, string itemId, string title)
    // The Print… item in a service's or a song's menu (#432). `kind` is a SheetPrinter.Kind.
    signal printRequested(int kind, string itemId, string title)

    component SidebarTab: AbstractButton {
        id: sidebarTab
        required property string name   // the tab it shows
        readonly property bool current: leftRail.tab === name
        default property alias trailing: trailingRow.data
        // Handles a library item dragged over the tab (#263). Only tabs that set it get the drag.
        property bool hearsLibraryDrags: false
        signal libraryDragEntered()
        signal libraryDropped(LibraryDrag source)

        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        Layout.fillWidth: true
        Layout.fillHeight: true
        topPadding: 0
        bottomPadding: 0
        leftPadding: Theme.xs
        rightPadding: Theme.xs

        // Takes focus out of the filter so the keys control the output again, as a song click does.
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
                onDropped: drop => {
                    sidebarTab.libraryDropped(drop.source as LibraryDrag)
                    drop.accept()
                }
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
                    // The tab switches to the open service so the item can be dropped in place.
                    hearsLibraryDrags: true
                    onLibraryDragEntered: leftRail.showOpenService()
                    // A release on the tab itself adds the item after the selection, as
                    // "Add to service" does.
                    onLibraryDropped: source => source?.addAt(-1)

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

    // The pages are stacked, with the current tab's page on top. Only the current page is visible,
    // but the page where a drag started stays shown beneath it until the drop, because hiding it
    // would cancel the drag.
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
                onSongDeleteAccepted: songId => leftRail.songDeleteAccepted(songId)
                onExportRequested: (songId, title) => leftRail.exportRequested(ExportItem.Song, songId, title)
                onSlidesExportRequested: (songId, title) => leftRail.slidesExportRequested(ExportItem.Song, songId, title)
                onPrintRequested: (songId, title) => leftRail.printRequested(SheetPrinter.Song, songId, title)
                onSongCreated: songId => {
                    leftRail.tab = "songs"   // File > New Song… works from any tab (#558)
                    leftRail.songCreated(songId)
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            color: Theme.bgPanel
            visible: leftRail.tab === "media" || mediaPane.dragging || presentationsPane.dragging
            z: leftRail.tab === "media" ? 1 : 0

            ColumnLayout {
                anchors.fill: parent
                spacing: 0

                // Four tabs don't fit the column at its narrowest, so presentations (#491) share
                // the Media tab.
                VSegmentedControl {
                    objectName: "mediaKindPicker"
                    Layout.fillWidth: true
                    Layout.margins: Theme.sm
                    Layout.bottomMargin: Theme.xs
                    compact: true
                    segmentFocusPolicy: Qt.NoFocus
                    model: [
                        { text: "Media", value: "media", objectName: "mediaKindMedia" },
                        { text: "Presentations", value: "presentations", objectName: "mediaKindPresentations" }
                    ]
                    currentIndex: leftRail.mediaKind === "presentations" ? 1 : 0
                    onActivated: index => leftRail.mediaKind = model[index].value
                }

                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true

                    MediaPane {
                        id: mediaPane
                        anchors.fill: parent
                        visible: leftRail.mediaKind === "media" || dragging
                        onTop: leftRail.tab === "media" && leftRail.mediaKind === "media"
                    }

                    PresentationsPane {
                        id: presentationsPane
                        actions: leftRail.itemMenus.actions
                        anchors.fill: parent
                        visible: leftRail.mediaKind === "presentations" || dragging
                        onExportRequested: (presentationId, title) =>
                            leftRail.exportRequested(ExportItem.Presentation, presentationId, title)
                        onSlidesExportRequested: (presentationId, title) =>
                            leftRail.slidesExportRequested(ExportItem.Presentation, presentationId, title)
                    }
                }
            }
        }

        Rectangle {
            anchors.fill: parent
            color: Theme.bgPanel
            visible: leftRail.tab === "services"
            z: leftRail.tab === "services" ? 1 : 0

            ColumnLayout {
                anchors.fill: parent
                visible: leftRail.page === "services"
                spacing: 0

                SourceList {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    menuFor: serviceId => servicePane.serviceMenuFor(serviceId)
                    itemMenus: leftRail.itemMenus
                    onServiceClicked: serviceId => leftRail.showService(serviceId)
                    onServiceDeleteRequested: (serviceId, title) => servicePane.askDeleteService(serviceId, title)
                }

                // A row's menu acts from this page, so what it did shows here too (#466). The
                // service pane, which has its own report line, is hidden on this page.
                ServiceReportLine {
                    name: "servicesReport"
                    Layout.fillWidth: true
                    Layout.margins: Theme.sm
                }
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
                            // The service stays open because "Add to service" adds to it.
                            onClicked: {
                                leftRail.drilledIn = false
                                // A click on a service leaves the list at once, so the Delete key can
                                // act on that service only after the operator comes back to its row
                                // (#557).
                                DeleteKey.pickKey("service:" + ServiceList.openId, leftRail)
                            }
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
                            // Out of the filter, or focus goes back to it when the menu closes
                            // and the keys stop driving the output.
                            onPressed: leftRail.forceActiveFocus()
                            onClicked: servicePane.serviceMenuFor(ServiceList.openId).popup()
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
                    itemMenus: leftRail.itemMenus
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    onPlanningCenterSettingsRequested: leftRail.planningCenterSettingsRequested()
                    onPreserviceCheckRequested: leftRail.preserviceCheckRequested()
                    onServiceCreated: leftRail.serviceCreated()
                    onExportRequested: (serviceId, title) => leftRail.exportRequested(ExportItem.Service, serviceId, title)
                    onSlidesExportRequested: (serviceId, title) =>
                        leftRail.slidesExportRequested(ExportItem.Service, serviceId, title)
                    onPrintRequested: (serviceId, title) => leftRail.printRequested(SheetPrinter.Service, serviceId, title)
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
                media: leftRail.mediaKind === "presentations" ? "Filter presentations" : "Filter media",
                service: "Filter items",
                services: "Filter songs, media and items"
            })[leftRail.page]
            text: SongLibrary.search
            onTextEdited: leftRail.setFilter(text)
            onCleared: leftRail.setFilter("")
        }
    }

    // Opening a service from anywhere shows its items (#263). serviceChanged also fires on every
    // edit, so only a change of service counts. An edit must not switch the operator away from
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

    // Shows the items of service `id`. If the service is already open, it isn't reopened, so it
    // keeps its selection.
    function showService(id: string) {
        if (ServiceList.openId !== id)
            ServiceList.openService(id)
        if (ServiceList.openId === id)
            leftRail.showOpenService()
    }

    // Shows the live service in one click.
    function showLiveService() {
        leftRail.showService(LiveState.liveServiceId)
    }

    function newService() {
        servicePane.newService()
    }

    function newSong() {
        songList.newSong()
    }

    function importFromPlanningCenter() {
        servicePane.importFromPlanningCenter()
    }

    function updateFromPlanningCenter(serviceId: string) {
        servicePane.updateFromPlanningCenter(serviceId)
    }

    function setFilter(text: string) {
        SongLibrary.search = text
        MediaLibrary.search = text
        PresentationLibrary.search = text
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
            PresentationLibrary.search = MediaLibrary.search
        }
    }
}
