pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The open service's items (#51): add the library's selected song, headers, and text or
// blank slides; drag items to reorder (Option+Up/Down moves the selected one). Click an item
// to see its slides. Drop media or a song from the library to add it at the drop position
// (#99, #263), or a file on an item that can show it (#622). The item and service menus set backgrounds. The service menu opens from the
// sidebar's rows (#157).
ColumnLayout {
    id: pane
    spacing: Theme.sm

    // Settings at the Planning Center tab, for signing in before an import (#262).
    signal planningCenterSettingsRequested()
    signal serviceCreated()   // by New service…, which also opened it
    signal preserviceCheckRequested()   // the open service's Pre-service check… (#354)
    signal exportRequested(string serviceId, string title)   // a service's Export… (#430)
    signal slidesExportRequested(string serviceId, string title)   // its Export Slides as Images… (#606)
    signal printRequested(string serviceId, string title)   // a service's Print… (#432)

    // The selected item, if it's an imported song not linked to the library yet (#55).
    readonly property var selectedPlaceholder: {
        const items = ServiceList.items
        const i = ServiceList.selectedIndex
        return i >= 0 && i < items.length && items[i].songPlaceholder ? items[i] : null
    }
    readonly property int rowHeight: 30
    // The sidebar's filter (#157): items whose title has it, with their headers.
    property string itemFilter: ""
    // What the list shows, each a ServiceList.items entry plus `itemIndex`, its index there:
    // every item but those a collapsed header folds (up to the next header); while filtering,
    // the matching items and their headers, folded or not.
    readonly property var rows: {
        const items = ServiceList.items
        const collapsed = ServiceList.collapsed
        // Every word, in any order, as SongLibrary::matches does for songs and media.
        const words = pane.itemFilter.toLowerCase().split(" ").filter(w => w !== "")
        const shown = []
        const show = i => shown.push(Object.assign({}, items[i], {itemIndex: i}))
        let header = -1
        let headerShown = false
        let folded = false
        for (let i = 0; i < items.length; ++i) {
            const title = items[i].title.toLowerCase()
            const matches = words.every(w => title.includes(w))
            if (items[i].kind === "header") {
                header = i
                folded = collapsed.includes(items[i].id)
                headerShown = matches
                if (matches)
                    show(i)
            } else if (words.length === 0 ? !folded : matches) {
                if (header >= 0 && !headerShown) {
                    show(header)
                    headerShown = true
                }
                show(i)
            }
        }
        return shown
    }
    // Rows of the list, not item indexes.
    property int dragFrom: -1
    property int dropAt: -1
    property int libraryDropAt: -1   // the row something dragged from the library will go in before
    property int fileDropRow: -1     // or the row whose item gets the dragged file (#622)

    // The item index a drop before list row `row` goes in at; past the last row, the end.
    function itemIndexAt(row: int): int {
        return row < pane.rows.length ? pane.rows[row].itemIndex : ServiceList.items.length
    }

    // The item index moveItem takes for a drag from list row `from` dropped on row `to`: where
    // the line shows, so after any hidden items above the next row. Down, moveItem puts the
    // item after `to`'s item, so it's the item before the next row's.
    function moveTarget(from: int, to: int): int {
        return to <= from ? pane.rows[to].itemIndex : pane.itemIndexAt(to + 1) - 1
    }

    function iconForKind(kind: string): string {
        switch (kind) {
        case "song": return "music"
        case "media": return "image"
        case "presentation": return "monitor"
        case "text": return "type"
        case "placeholder": return "alert-triangle"
        default: return "layers"
        }
    }

    // How many items the service has and how long its media runs (#409).
    Label {
        objectName: "serviceTotals"
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.topMargin: Theme.xs
        visible: text !== ""
        text: ServiceList.totals
        elide: Text.ElideRight
        font: Theme.fontCaption
        color: Theme.textSecondary
    }

    // The preflight (#100): what's missing or damaged, before the service.
    VCallout {
        objectName: "preflightSummary"
        readonly property bool hasProblems: ServiceList.preflightSummary !== ""
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        visible: text !== ""
        compact: true
        tone: hasProblems ? "danger" : "warning"
        icon: hasProblems ? "alert-circle" : "refresh-cw"
        text: [ServiceList.preflightChecking ? "Checking media\u2026" : "", ServiceList.preflightSummary]
              .filter(t => t !== "").join(" ")
        font: Theme.fontCaption
    }

    PreserviceCallout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        onReviewRequested: pane.preserviceCheckRequested()
    }

    ListView {
        id: list
        objectName: "serviceItems"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // A new model scrolls the list to the top, which is correct for another service or filter. After a
        // change to the service shown, the list returns to its previous position. MediaPane does the same.
        readonly property var rows: pane.rows
        property string shownList: ""
        function showRows() {
            const shown = ServiceList.openId + "\n" + pane.itemFilter
            const y = shown === shownList ? contentY - originY : 0
            shownList = shown
            model = rows
            forceLayout()
            contentY = originY + Math.max(0, Math.min(y, contentHeight - height))
        }
        onRowsChanged: showRows()
        Component.onCompleted: showRows()
        ScrollBar.vertical: VScrollBar {}

        delegate: Item {
            id: row
            required property var modelData
            required property int index   // the list row
            readonly property int itemIndex: modelData.itemIndex
            readonly property bool isHeader: modelData.kind === "header"
            readonly property bool isCollapsed: isHeader && ServiceList.collapsed.includes(modelData.id)
            readonly property bool isLive: modelData.id === LiveState.itemId
            readonly property bool isSelected: itemIndex === ServiceList.selectedIndex
            objectName: "serviceItem" + itemIndex
            width: list.width
            height: pane.rowHeight
            opacity: pane.dragFrom === index ? 0.45 : 1.0

            HoverHandler { id: rowHover }

            // Only while the item is still selected, because going live can change the selection (#557).
            DeleteTarget {
                id: deleteTarget
                anchors.fill: parent
                key: "item:" + row.modelData.id
                enabled: row.isSelected
                onRequested: pane.removeItem(ServiceList.openId, row.modelData.id, row.modelData.title)
            }

            // Inset macOS-style rounded row backdrop.
            VListRowBackground {
                id: rowBg
                objectName: "itemRowBackground" + row.itemIndex
                anchors.fill: parent
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm
                anchors.topMargin: 1
                anchors.bottomMargin: 1
                selected: row.isSelected
                hovered: rowHover.hovered
                live: row.isLive
                liveColor: LiveMark.onScreen ? Theme.live : Theme.offScreen
                restColor: row.isHeader ? Theme.bgSurface : "transparent"
            }
            // The item gets the file that's dragged over it.
            Rectangle {
                visible: pane.fileDropRow === row.index
                anchors.fill: rowBg
                radius: rowBg.radius
                color: "transparent"
                border.width: 2
                border.color: Theme.accent
            }

            // Leading kind icon (hidden on section headers).
            VIcon {
                id: kindIcon
                objectName: "itemIcon" + row.itemIndex
                visible: !row.isHeader
                anchors.left: rowBg.left
                anchors.leftMargin: Theme.sm + 2
                anchors.verticalCenter: parent.verticalCenter
                name: pane.iconForKind(row.modelData.kind)
                size: 13
                color: row.modelData.kind === "placeholder" ? Theme.warning
                     : (row.isLive ? rowBg.liveColor
                     : (row.isSelected ? Theme.accent
                     : (rowHover.hovered ? Theme.textSecondary : Theme.textTertiary)))
            }

            // A header folds the items under it (#157); Show folds with it.
            Item {
                id: collapseToggle
                objectName: "itemCollapse" + row.itemIndex
                visible: row.isHeader
                anchors.left: rowBg.left
                anchors.leftMargin: Theme.xs + 2
                anchors.verticalCenter: parent.verticalCenter
                width: 18
                height: 18
                z: 1   // over the row's MouseArea, so a click reaches it

                VIcon {
                    objectName: "itemCollapseIcon" + row.itemIndex
                    anchors.centerIn: parent
                    name: row.isCollapsed ? "chevron-right" : "chevron-down"
                    size: 13
                    color: collapseHover.hovered ? Theme.textPrimary : Theme.textSecondary
                }
                HoverHandler { id: collapseHover }
                TapHandler {
                    onTapped: ServiceList.setCollapsed(row.modelData.id, !row.isCollapsed)
                }
            }

            // Direct child of serviceItem<itemIndex> (expected by tst_operator's removed-item check).
            Label {
                objectName: "itemTitle" + row.itemIndex
                anchors.left: row.isHeader ? collapseToggle.right : kindIcon.right
                anchors.leftMargin: row.isHeader ? Theme.xs : Theme.xs + 3
                anchors.right: trailing.left
                anchors.rightMargin: Theme.sm
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: row.modelData.pcoRemoved ? row.modelData.title + " (removed in Planning Center)"
                      : row.modelData.needsFile ? row.modelData.title + " (needs a file)"
                      : !row.modelData.songPlaceholder ? row.modelData.title
                      : row.modelData.suggestions.length > 0
                        ? row.modelData.title + " (confirm: " + row.modelData.suggestions[0].title + "?)"
                        : row.modelData.title + " (song not in library)"
                font.pixelSize: row.isHeader ? Theme.fontSizeSection : Theme.fontSizeBody
                font.weight: row.isHeader ? Font.Bold : (row.isSelected || row.isLive ? Font.Medium : Font.Normal)
                font.letterSpacing: row.isHeader ? Theme.letterSpacingSection : 0
                font.strikeout: row.modelData.pcoRemoved
                font.capitalization: row.isHeader ? Font.AllUppercase : Font.MixedCase
                color: row.modelData.pcoRemoved ? Theme.textTertiary
                     : (row.isHeader ? Theme.textSecondary
                     : (row.isSelected || row.isLive || rowHover.hovered ? Theme.textPrimary
                     : (row.modelData.hasSlides ? Theme.textPrimary : Theme.textSecondary)))
            }

            // The markers at the right end of the row. A hidden marker takes no space.
            Row {
                id: trailing
                anchors.right: rowBg.right
                anchors.rightMargin: trailing.width > 0 ? Theme.xs + 2 : 0
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.xs + 2
                z: 1   // over the row's MouseArea, so a click on the warning reaches it

                // A media item's video length (#409).
                Label {
                    objectName: "itemDuration" + row.itemIndex
                    visible: text !== ""
                    height: warning.height
                    verticalAlignment: Text.AlignVCenter
                    text: row.modelData.duration
                    font: Theme.fontMonoCaption
                    color: Theme.textSecondary
                }

                // The item shows, but not as configured (#93), for example with a missing template or
                // a bad override, or a presentation's deck changed since it was imported (#347). The
                // marker is red when the preflight found the item's media missing or damaged (#100),
                // or found that the item's song or presentation isn't in the library (#528), so the
                // item shows nothing. Click the marker to fix the problem.
                Rectangle {
                    id: warning
                    objectName: "itemWarning" + row.itemIndex
                    readonly property bool serious: row.modelData.mediaWarnings !== "" || row.modelData.missing !== ""
                    readonly property string toolTipText: [row.modelData.missing, row.modelData.mediaWarnings,
                                                           row.modelData.deckWarning, row.modelData.warnings]
                                                          .filter(w => w !== "").join("\n")
                    visible: toolTipText !== ""
                    width: 18
                    height: 18
                    radius: Theme.radiusPill
                    color: serious ? Theme.danger : Theme.warning

                    Label {
                        anchors.centerIn: parent
                        text: "!"
                        font.pixelSize: Theme.fontSizeCaption
                        font.weight: Font.Bold
                        color: Theme.textOn(warning.color)
                    }
                    HoverHandler { id: warningHover }
                    TapHandler {
                        onTapped: {
                            ServiceList.pick(row.itemIndex)
                            itemMenu.popup()
                        }
                    }
                    VTooltip {
                        visible: warningHover.hovered && warning.toolTipText !== ""
                        text: warning.toolTipText
                    }
                }
            }

            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                property real pressY: 0
                onPressed: mouse => {
                    pressY = mouse.y
                    pane.forceActiveFocus()   // out of the search field, so keys drive slides again
                }
                onPositionChanged: mouse => {
                    if (!(mouse.buttons & Qt.LeftButton))
                        return
                    if (pane.dragFrom < 0 && Math.abs(mouse.y - pressY) < 6)
                        return
                    pane.dragFrom = row.index
                    const y = mapToItem(list.contentItem, mouse.x, mouse.y).y
                    pane.dropAt = Math.max(0, Math.min(list.count - 1, Math.floor(y / pane.rowHeight)))
                }
                onReleased: mouse => {
                    if (pane.dragFrom >= 0) {
                        const to = pane.moveTarget(pane.dragFrom, pane.dropAt)
                        ServiceList.moveItem(pane.rows[pane.dragFrom].itemIndex, to)
                        pane.dragFrom = -1
                        pane.dropAt = -1
                    } else {
                        ServiceList.pick(row.itemIndex)
                        DeleteKey.pick(deleteTarget)
                        if (mouse.button === Qt.RightButton)
                            (row.modelData.songPlaceholder ? resolveMenu : itemMenu).popup()
                    }
                }
                onCanceled: {
                    pane.dragFrom = -1
                    pane.dropAt = -1
                }
            }
        }

        // Clean 2px accent insertion line with end-cap dot for drag reorder.
        Item {
            parent: list.contentItem
            visible: pane.dragFrom >= 0 && pane.dropAt !== pane.dragFrom
            x: Theme.sm
            width: Math.max(0, list.width - Theme.sm * 2)
            height: 6
            y: (pane.dropAt + (pane.dropAt > pane.dragFrom ? 1 : 0)) * pane.rowHeight - 3
            z: 2

            Rectangle {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                width: 6
                height: 6
                radius: Theme.radiusPill
                color: Theme.accent
            }
            Rectangle {
                anchors.left: parent.left
                anchors.leftMargin: 4
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 2
                radius: 1
                color: Theme.accent
            }
        }

        // A 2px accent-colored insertion line with an end-cap dot, shown for an item dragged
        // from the library.
        Item {
            parent: list.contentItem
            visible: pane.libraryDropAt >= 0
            x: Theme.sm
            width: Math.max(0, list.width - Theme.sm * 2)
            height: 6
            y: pane.libraryDropAt * pane.rowHeight - 3
            z: 2

            Rectangle {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                width: 6
                height: 6
                radius: Theme.radiusPill
                color: Theme.accent
            }
            Rectangle {
                anchors.left: parent.left
                anchors.leftMargin: 4
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                height: 2
                radius: 1
                color: Theme.accent
            }
        }

        // Accepts a song or media item dragged from the library, and a deck, PDF or folder of slide
        // images dragged in from Finder (#345, #344, #515). A deck, PDF or folder becomes a
        // presentation item at the drop position. An image or a video, from either place, dropped on an
        // item that can show it becomes that item's file (#622).
        DropArea {
            objectName: "serviceLibraryDrop"
            anchors.fill: parent
            keys: ["application/x-visualis-library-item", "text/uri-list"]   // LibraryDrag's, and files
            enabled: ServiceList.openId !== ""
            function rowAt(y: real): int {
                return Math.max(0, Math.min(list.count, Math.round((y + list.contentY) / pane.rowHeight)))
            }
            function deckIn(urls: list<url>): url {
                return urls.find(u => DeckImporter.canImport(u)) ?? ""
            }
            // One file, because an item shows one.
            function hasMediaFile(urls: list<url>): bool {
                return urls.length === 1 && MediaLibrary.canImport(urls[0])
            }
            // The row whose item a drop at `y` gives the file to, or -1. A media tile can also go in between
            // two items, so near a row's edges it does that.
            function fileRowAt(y: real, isTile: bool): int {
                const place = (y + list.contentY) / pane.rowHeight
                const row = Math.floor(place)
                const edge = isTile ? 0.25 : 0
                const onItem = place - row >= edge && place - row < 1 - edge
                return onItem && (pane.rows[row]?.canTakeMedia ?? false) ? row : -1
            }
            function fileRowFor(drag: var): int {
                const isTile = (drag.source as MediaDrag) !== null
                return isTile || hasMediaFile(drag.urls) ? fileRowAt(drag.y, isTile) : -1
            }
            onEntered: drag => {
                if (!(drag.source as LibraryDrag))
                    drag.accepted = hasMediaFile(drag.urls) || (!DeckImporter.busy && deckIn(drag.urls).toString() !== "")
            }
            onPositionChanged: drag => {
                pane.fileDropRow = fileRowFor(drag)
                const onlyOnAnItem = !(drag.source as LibraryDrag) && hasMediaFile(drag.urls)
                pane.libraryDropAt = pane.fileDropRow >= 0 || onlyOnAnItem ? -1 : rowAt(drag.y)
                if (onlyOnAnItem)
                    drag.accepted = pane.fileDropRow >= 0
            }
            onExited: {
                pane.libraryDropAt = -1
                pane.fileDropRow = -1
            }
            onDropped: drop => {
                const source = drop.source as LibraryDrag
                const at = pane.itemIndexAt(rowAt(drop.y))
                const fileRow = fileRowFor(drop)
                pane.libraryDropAt = -1
                pane.fileDropRow = -1
                if (fileRow >= 0) {
                    const service = ServiceList.openId
                    const item = pane.rows[fileRow]
                    const tile = drop.source as MediaDrag
                    if (tile) {
                        pane.giveItemFile(service, item, tile.assetId)
                    } else {
                        const file = drop.urls[0]
                        itemMediaDialog.run(item.id, "Change the file of \"" + item.title + "\"?", "Change",
                                            () => ServiceList.importIntoItem(service, item.id, file))
                    }
                    drop.accept()
                } else if (source) {
                    source.addAt(at)
                    drop.accept()
                } else if (DeckImporter.importDeck(ServiceList.openId, deckIn(drop.urls), at)) {
                    drop.accept()
                }
            }
        }

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.max(0, parent.width - Theme.xl)
            visible: list.count === 0
            spacing: Theme.xs + 2

            VIcon {
                Layout.alignment: Qt.AlignHCenter
                name: "list"
                size: 22
                color: Theme.textTertiary
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font: Theme.fontCaption
                color: Theme.textSecondary
                text: ServiceList.openId === "" ? "Open or create a service."
                      : ServiceList.items.length > 0 ? "No items match." : "Add songs from the library."
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: serviceReportRow.visible || deckProgress.visible ? 0 : Theme.sm
        spacing: Theme.xs + 2

        VButton {
            objectName: "addSongToService"
            Layout.fillWidth: true
            text: "Add song"
            iconName: "plus"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            enabled: ServiceList.openId !== ""
            onClicked: songPicker.open()
        }
        VButton {
            id: resolveButton
            objectName: "resolvePlaceholder"
            text: "Resolve…"
            iconName: "link"
            variant: "primary"
            compact: true
            focusPolicy: Qt.NoFocus
            visible: pane.selectedPlaceholder !== null
            onClicked: resolveMenu.popup(resolveButton, 0, resolveButton.height + 2)
        }
        VIconButton {
            id: addButton
            iconName: "plus"
            compact: true
            focusPolicy: Qt.NoFocus
            enabled: ServiceList.openId !== ""
            tooltipText: "Add header, text, scripture, presentation, or blank slide"
            onClicked: addMenu.popup(addButton, 0, addButton.height + 2)
        }
    }

    DeckImportStatus {
        id: deckProgress
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: Theme.sm
    }

    ServiceReportLine {
        id: serviceReportRow
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: Theme.sm
    }

    // The sidebar's service rows (#157) open this menu for their service.
    function popupServiceMenu(serviceId: string) {
        serviceMenu.forServiceId = serviceId
        serviceMenu.popup()
    }

    // Used by the menu's Delete… and by the Delete key on a service's row (#557).
    function askDeleteService(serviceId: string, title: string) {
        deleteDialog.forServiceId = serviceId
        deleteDialog.forServiceTitle = title
        deleteDialog.open()
    }

    // Used by the menus' Remove from service and by the Delete key (#557). It asks first only when the
    // item is live.
    function removeItem(serviceId: string, itemId: string, title: string) {
        if (itemId === LiveState.itemId)
            removeLiveDialog.ask(serviceId, itemId, title)
        else
            ServiceList.removeItem(serviceId, itemId)
    }

    // Used by the menu's Choose media… and by a media tile dropped on the item (#622).
    function giveItemFile(serviceId: string, item: var, assetId: string) {
        itemMediaDialog.run(item.id, "Change the file of \"" + item.title + "\"?", "Change",
                            () => ServiceList.fillWithMedia(serviceId, item.id, assetId))
    }

    function newService() {
        pane.ask("New service", "Service name", false, "", name => {
            if (ServiceList.createService(name))
                pane.serviceCreated()
            else
                nameDialog.problem = ServiceList.report
        })
    }

    // Runs `action` now, or once the saved sign-in has been read. Until then the operator sees
    // that the sign-in is being checked and can cancel (#284).
    function afterSignInCheck(action) {
        if (!PlanningCenter.loading) {
            action()
            return
        }
        checkingSignInDialog.whenDone = action
        checkingSignInDialog.open()
    }

    // Reads the service's plan again and shows what changed, so the operator can Apply or Cancel (#56).
    function updateFromPlanningCenter(serviceId: string) {
        afterSignInCheck(() => {
            reimportDialog.open()
            PlanImporter.reimport(serviceId)
        })
    }

    // Every Planning Center import starts here (#262). Signed out, it says why instead of
    // doing nothing.
    function importFromPlanningCenter() {
        afterSignInCheck(() => {
            if (PlanningCenter.signedIn)
                planPicker.open()
            else
                signInFirstDialog.open()
        })
    }

    // The sidebar's Services + (#262): a blank service or a Planning Center import.
    function popupNewServiceMenu() {
        newServiceMenu.popup()
    }

    ServiceMenu {
        id: newServiceMenu
        objectName: "newServiceMenu"
        VMenuItem {
            objectName: "newServiceItem"
            text: "New service…"
            shortcutText: "\u2318N"
            onTriggered: pane.newService()
        }
        VMenuItem {
            objectName: "newServiceImport"
            text: "Import from Planning Center…"
            shortcutText: "\u21E7\u2318I"
            enabled: SongLibrary.error === ""   // nowhere to keep the service, as for the +
            onTriggered: pane.importFromPlanningCenter()
        }
    }

    ServiceMenu {
        id: serviceMenu
        objectName: "serviceMenu"
        VMenuItem {
            objectName: "openService"
            text: "Open"
            enabled: serviceMenu.serviceId !== "" && !serviceMenu.serviceIsOpen
            onTriggered: ServiceList.openService(serviceMenu.serviceId)
        }
        VMenuItem { text: "New service…"; shortcutText: "\u2318N"; onTriggered: pane.newService() }
        VMenuItem {
            objectName: "importFromPlanningCenter"
            text: "Import from Planning Center…"
            shortcutText: "\u21E7\u2318I"
            enabled: SongLibrary.error === ""   // nowhere to keep the service, as for the +
            onTriggered: pane.importFromPlanningCenter()
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "renameService"
            text: "Rename…"
            enabled: serviceMenu.forService
            onTriggered: {
                const serviceId = serviceMenu.serviceId
                pane.ask("Rename service", "Service name", false, serviceMenu.serviceTitle,
                         name => ServiceList.renameService(serviceId, name))
            }
        }
        VMenuItem {
            objectName: "reimportService"
            text: "Update from Planning Center…"
            enabled: serviceMenu.serviceImported && !PlanImporter.busy
            onTriggered: pane.updateFromPlanningCenter(serviceMenu.serviceId)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "checkMedia"
            text: "Check media"
            enabled: serviceMenu.forService
            onTriggered: ServiceList.runPreflight(serviceMenu.serviceId)
        }
        // The pre-service check (#354) covers displays and MIDI as well as the media. Displays
        // and MIDI belong to this computer, so only the open service, the one about to go live,
        // shows the check.
        VMenuItem {
            objectName: "preserviceCheck"
            text: "Pre-service check…"
            enabled: serviceMenu.serviceIsOpen
            onTriggered: pane.preserviceCheckRequested()
        }
        VMenuItem {
            objectName: "serviceBackground"
            text: "Default background…"
            enabled: serviceMenu.forService
            onTriggered: {
                const serviceId = serviceMenu.serviceId
                backgroundPicker.pick(serviceMenu.serviceBackgroundId,
                                      id => ServiceList.setServiceBackground(serviceId, id))
            }
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "printService"
            text: "Print…"
            enabled: serviceMenu.forService
            onTriggered: pane.printRequested(serviceMenu.serviceId, serviceMenu.serviceTitle)
        }
        VMenuItem {
            objectName: "exportService"
            text: "Export…"
            enabled: serviceMenu.forService && !LibraryExporter.running
            onTriggered: pane.exportRequested(serviceMenu.serviceId, serviceMenu.serviceTitle)
        }
        VMenuItem {
            objectName: "exportServiceSlides"
            text: "Export Slides as Images…"
            enabled: serviceMenu.forService && !SlideExporter.running
            onTriggered: pane.slidesExportRequested(serviceMenu.serviceId, serviceMenu.serviceTitle)
        }
        VMenuItem {
            objectName: "deleteService"
            text: "Delete…"
            enabled: serviceMenu.forService
            shortcutText: "\u232B"
            onTriggered: pane.askDeleteService(serviceMenu.serviceId, serviceMenu.serviceTitle)
        }
    }

    // Shows on the next slide, not at once: a background changes only when a slide does.
    QtObject {
        readonly property BackgroundPicker picker: BackgroundPicker {
            id: backgroundPicker
            objectName: "serviceBackgroundPicker"
            parent: pane.Overlay.overlay ? pane.Overlay.overlay : pane
            anchors.centerIn: parent
            margins: Theme.sm
        }
    }

    QtObject {
        readonly property BackgroundPicker picker: BackgroundPicker {
            id: itemMediaPicker
            objectName: "itemMediaPicker"
            title: "Choose Media"
            mediaOnly: true
            parent: pane.Overlay.overlay ? pane.Overlay.overlay : pane
            anchors.centerIn: parent
            margins: Theme.sm
        }
    }

    SongPicker { id: songPicker }
    ReimportDialog { id: reimportDialog }
    PlanPickerDialog {
        id: planPicker
        objectName: "servicePlanPicker"
    }
    // Also when the plan picker re-imports a plan that's already a service.
    Connections {
        target: PlanImporter
        function onReimportChanged() {
            if (PlanImporter.reimportServiceId !== "" && !reimportDialog.visible)
                reimportDialog.open()
        }
    }

    ServiceMenu {
        id: addMenu
        objectName: "addMenu"
        VMenuItem {
            objectName: "addHeader"
            text: "Header…"
            enabled: addMenu.serviceId !== ""
            onTriggered: {
                const serviceId = addMenu.serviceId
                pane.ask("New header", "Header, e.g. Worship", false, "",
                         name => ServiceList.addHeader(serviceId, name))
            }
        }
        VMenuItem {
            objectName: "addText"
            text: "Text…"
            enabled: addMenu.serviceId !== ""
            onTriggered: {
                const serviceId = addMenu.serviceId
                pane.ask("New text slide", "Title", true, "",
                         (name, body) => ServiceList.addText(serviceId, name, body))
            }
        }
        // A reading (#206): its reference is read as it's typed, and OK waits until it reads.
        VMenuItem {
            objectName: "addScripture"
            text: "Scripture…"
            enabled: addMenu.serviceId !== ""
            onTriggered: {
                const serviceId = addMenu.serviceId
                pane.ask("New reading", "e.g. Romans 8:28-39", false, "",
                         reference => ServiceList.addScripture(serviceId, reference, -1),
                         {
                             label: "Reference",
                             check: text => {
                                 const r = BibleLibrary.checkReference(text)
                                 return { ok: r.ok, message: r.ok ? r.reference + " (" + BibleLibrary.defaultTranslation + ")"
                                                                  : text.trim() === "" ? "" : r.error }
                             }
                         })
            }
        }
        VMenuItem {
            objectName: "addBlank"
            text: "Blank slide"
            enabled: addMenu.serviceId !== ""
            onTriggered: ServiceList.addText(addMenu.serviceId, "Blank", "")
        }
        // A deck or PDF, which the importer turns into slides (#345, #344).
        VMenuItem {
            objectName: "addPresentation"
            text: "Presentation…"
            enabled: addMenu.serviceId !== "" && !DeckImporter.busy
            onTriggered: {
                deckDialog.serviceId = addMenu.serviceId
                deckDialog.open()
            }
        }
        // A folder of PNG or JPEG slides exported by the program that made the deck. The slides
        // keep the deck's fonts (#515).
        VMenuItem {
            objectName: "addSlideImages"
            text: "Folder of slide images…"
            enabled: addMenu.serviceId !== "" && !DeckImporter.busy
            onTriggered: {
                slideImagesDialog.serviceId = addMenu.serviceId
                slideImagesDialog.open()
            }
        }
    }

    FileDialog {
        id: deckDialog
        objectName: "deckDialog"
        property string serviceId
        title: "Choose a presentation"
        nameFilters: DeckImporter.nameFilters
        onAccepted: DeckImporter.importDeck(serviceId, selectedFile, -1)
    }

    FolderDialog {
        id: slideImagesDialog
        objectName: "slideImagesDialog"
        property string serviceId
        title: "Choose a folder of slide images"
        onAccepted: DeckImporter.importDeck(serviceId, selectedFolder, -1)
    }

    ServiceMenu {
        id: itemMenu
        objectName: "itemMenu"
        forItem: true
        VMenuItem {
            objectName: "editTextItem"
            text: "Edit text…"
            enabled: itemMenu.item?.kind === "text"
            onTriggered: {
                const serviceId = itemMenu.serviceId
                const itemId = itemMenu.itemId
                pane.ask("Edit text slide", "Title", true, itemMenu.item?.title ?? "",
                         (name, body) => ServiceList.editText(serviceId, itemId, name, body),
                         { body: itemMenu.item?.body ?? "" })
            }
        }
        VMenuSeparator {}
        // The template for this service only (#95); the song keeps its own.
        TemplateChoiceMenu {
            id: templateMenu
            objectName: "itemTemplateMenu"
            title: "Template"
            // The kind of template the item draws with, from templateKindFor.
            readonly property string kind: itemMenu.item?.templateKind ?? "lyrics"
            chosen: itemMenu.item?.templateId ?? ""
            noneText: ({ scripture: "The reading's default", title: "The built-in Title" })[kind] ?? "The song's own"
            noneObjectName: "itemTemplateOwn"
            entryObjectNamePrefix: "itemTemplate_"
            canChoose: itemMenu.itemId !== ""
            // Lists templates of the item's own kind, so a reading's attribution has a region to go in.
            // The menu also lists and checks a template of another kind if the item already uses it,
            // so the operator sees it. A text item made before title templates existed can use one (#363).
            entries: {
                const kind = templateMenu.kind
                // The "The built-in Title" entry above is already that template. Text items can
                // also use a lower-third template to show on the lower-third layer (#385).
                const ofKind = { scripture: TemplateLibrary.scriptureEntries,
                                 title: TemplateLibrary.titleEntries.filter(t => !t.builtIn)
                                     .concat(TemplateLibrary.lowerThirdEntries) }
                return ofKind[kind] ?? TemplateLibrary.entries.filter(t => t.kind === kind)
            }
            onChose: templateId => ServiceList.setItemTemplate(itemMenu.serviceId, itemMenu.itemId, templateId)
        }
        // Overrides which outputs show a lower-third item (#387).
        VMenu {
            id: lowerThirdRouteMenu
            objectName: "itemLowerThirdRouteMenu"
            title: "Show on"
            enabled: itemMenu.item?.usesLowerThird ?? false
            readonly property string chosen: itemMenu.item?.lowerThirdRoute ?? ""
            readonly property string templateLabel: {
                switch (itemMenu.item?.templateLowerThirdRoute ?? "both") {
                case "main": return "Main screen"
                case "livestream": return "Livestream"
                default: return "Both"
                }
            }
            VMenuItem {
                objectName: "itemRouteDefault"
                text: "Template's default (" + lowerThirdRouteMenu.templateLabel + ")"
                inChoiceList: true
                chosen: lowerThirdRouteMenu.chosen === ""
                enabled: itemMenu.itemId !== ""
                onTriggered: ServiceList.setItemLowerThirdRoute(itemMenu.serviceId, itemMenu.itemId, "")
            }
            VMenuSeparator {}
            VMenuItem {
                objectName: "itemRoute_both"
                text: "Both (Main & Livestream)"
                inChoiceList: true
                chosen: lowerThirdRouteMenu.chosen === "both"
                enabled: itemMenu.itemId !== ""
                onTriggered: ServiceList.setItemLowerThirdRoute(itemMenu.serviceId, itemMenu.itemId, "both")
            }
            VMenuItem {
                objectName: "itemRoute_main"
                text: "Main screen only"
                inChoiceList: true
                chosen: lowerThirdRouteMenu.chosen === "main"
                enabled: itemMenu.itemId !== ""
                onTriggered: ServiceList.setItemLowerThirdRoute(itemMenu.serviceId, itemMenu.itemId, "main")
            }
            VMenuItem {
                objectName: "itemRoute_livestream"
                text: "Livestream only"
                inChoiceList: true
                chosen: lowerThirdRouteMenu.chosen === "livestream"
                enabled: itemMenu.itemId !== ""
                onTriggered: ServiceList.setItemLowerThirdRoute(itemMenu.serviceId, itemMenu.itemId, "livestream")
            }
        }
        // Picks the look of a reading's reference (#417). The chosen template's reference region draws the reference.
        TemplateChoiceMenu {
            objectName: "itemReferenceMenu"
            title: "Reference"
            enabled: itemMenu.item?.kind === "scripture"
            chosen: itemMenu.item?.referenceTemplateId ?? ""
            noneText: "Same as the verse"
            noneObjectName: "itemReferenceOwn"
            entryObjectNamePrefix: "itemReference_"
            canChoose: itemMenu.itemId !== ""
            // Scripture templates with a reference region. The one already chosen is listed and
            // checked even if it can't draw the reference now, so the operator sees what's chosen.
            entries: TemplateLibrary.scriptureEntries.filter(t => t.hasReference)
            allTemplates: TemplateLibrary.entries.concat(TemplateLibrary.scriptureEntries)
            onChose: templateId => ServiceList.setReadingReferenceTemplate(itemMenu.serviceId, itemMenu.itemId,
                                                                           templateId)
        }
        // Over the song's and its groups' own, for this service only (#99).
        VMenuItem {
            objectName: "itemBackground"
            text: "Background…"
            enabled: itemMenu.item?.canHaveBackground ?? false
            onTriggered: {
                const serviceId = itemMenu.serviceId
                const itemId = itemMenu.itemId
                backgroundPicker.pick(itemMenu.item?.backgroundId ?? "",
                                      id => ServiceList.setItemBackground(serviceId, itemId, id))
            }
        }
        // The file of a media item, or of a plain plan item such as "Welcome" (#622).
        VMenuItem {
            objectName: "chooseItemMedia"
            text: "Choose media…"
            enabled: itemMenu.item?.canTakeMedia ?? false
            onTriggered: {
                const serviceId = itemMenu.serviceId
                const item = itemMenu.item
                itemMediaPicker.pick(item.mediaId, id => pane.giveItemFile(serviceId, item, id))
            }
        }
        VMenuItem {
            objectName: "clearItemMedia"
            text: "Clear media"
            enabled: itemMenu.item?.canClearMedia ?? false
            onTriggered: {
                const serviceId = itemMenu.serviceId
                const itemId = itemMenu.itemId
                itemMediaDialog.run(itemId, "Clear the file of \"" + itemMenu.item.title + "\"?", "Clear",
                                    () => ServiceList.clearItemMedia(serviceId, itemId))
            }
        }
        // The length that the stage's Item time box counts against (#562).
        VMenuItem {
            objectName: "itemPlannedLength"
            text: "Planned length…"
            enabled: itemMenu.item !== null && itemMenu.item.kind !== "header"
            onTriggered: plannedLengthDialog.openFor(itemMenu.serviceId, itemMenu.item)
        }
        // Moves the item through its slides by itself (#377).
        VMenuItem {
            objectName: "itemSlideTimer"
            text: "Slide timer…"
            enabled: itemMenu.item !== null && itemMenu.item.kind !== "header"
            onTriggered: slideTimerDialog.openFor(itemMenu.serviceId, itemMenu.item)
        }
        // The item's own media is missing or damaged (#100). A song's or group's own background
        // is changed in the song editor.
        VMenuSeparator {}
        VMenuItem {
            objectName: "relinkMedia"
            text: "Relink media…"
            enabled: itemMenu.item?.canRelink ?? false
            onTriggered: {
                const serviceId = itemMenu.serviceId
                const itemId = itemMenu.itemId
                backgroundPicker.pick("", id => ServiceList.relinkItem(serviceId, itemId, id))
            }
        }
        VMenuItem {
            objectName: "removeMissingMedia"
            text: itemMenu.item?.kind === "media" ? "Remove missing media" : "Remove missing background"
            enabled: itemMenu.item?.canRelink ?? false
            onTriggered: ServiceList.removeMissingMedia(itemMenu.serviceId, itemMenu.itemId)
        }
        // Converts the deck again from its file. The item keeps its place and settings (#347).
        VMenuItem {
            objectName: "reimportDeck"
            text: "Re-import deck"
            enabled: (itemMenu.item?.canReimport ?? false) && !DeckImporter.busy
            onTriggered: DeckImporter.reimportDeck(itemMenu.serviceId, itemMenu.itemId)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "removeServiceItem"
            text: "Remove from service"
            shortcutText: "\u232B"
            enabled: itemMenu.itemId !== ""
            onTriggered: pane.removeItem(itemMenu.serviceId, itemMenu.itemId, itemMenu.item?.title ?? "")
        }
    }

    // An imported song with no library song yet: confirm a suggestion, link the song picked
    // in the library (search there first), make it from pasted lyrics, or leave a blank slide.
    ServiceMenu {
        id: resolveMenu
        objectName: "resolveMenu"
        forItem: true
        Instantiator {
            model: resolveMenu.item?.songPlaceholder ? resolveMenu.item.suggestions : []
            delegate: VMenuItem {
                required property int index
                required property var modelData
                objectName: "resolveSuggestion" + index
                text: "Use \u201c" + modelData.title + "\u201d"
                onTriggered: ServiceList.linkSong(resolveMenu.serviceId, resolveMenu.itemId, modelData.id)
            }
            onObjectAdded: (index, object) => resolveMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => resolveMenu.removeItem(object)
        }
        VMenuItem {
            objectName: "resolveUseLibrarySong"
            text: SongLibrary.selectedTitle !== "" ? "Use library song \u201c" + SongLibrary.selectedTitle + "\u201d"
                                                   : "Use library song (pick one in the library first)"
            enabled: resolveMenu.itemId !== "" && SongLibrary.selectedId !== ""
            onTriggered: ServiceList.linkSong(resolveMenu.serviceId, resolveMenu.itemId, SongLibrary.selectedId)
        }
        VMenuItem {
            objectName: "resolvePaste"
            text: "New song from pasted lyrics…"
            enabled: resolveMenu.itemId !== ""
            onTriggered: {
                pasteDialog.forServiceId = resolveMenu.serviceId
                pasteDialog.forItemId = resolveMenu.itemId
                pasteDialog.initialTitle = resolveMenu.item?.title ?? ""
                pasteDialog.open()
            }
        }
        VMenuItem {
            objectName: "resolveLeaveBlank"
            text: "Leave as a blank slide"
            enabled: resolveMenu.itemId !== ""
            onTriggered: ServiceList.leaveBlank(resolveMenu.serviceId, resolveMenu.itemId)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "removePlaceholderItem"
            text: "Remove from service"
            shortcutText: "\u232B"
            enabled: resolveMenu.itemId !== ""
            onTriggered: pane.removeItem(resolveMenu.serviceId, resolveMenu.itemId, resolveMenu.item?.title ?? "")
        }
    }

    PasteSongDialog {
        id: pasteDialog
        objectName: "resolvePasteDialog"
        property string forServiceId: ""
        property string forItemId: ""
        onCreated: songId => ServiceList.linkPastedSong(pasteDialog.forServiceId, pasteDialog.forItemId, songId)
    }

    property var pendingChoice: null
    // `options`: {label, body, check} as NameDialog's nameLabel, initialBody and check; all optional.
    function ask(title: string, placeholder: string, withBody: bool, initial: string, then: var, options: var) {
        nameDialog.title = title
        nameDialog.placeholder = placeholder
        nameDialog.withBody = withBody
        nameDialog.initialName = initial
        nameDialog.initialBody = options?.body ?? ""
        nameDialog.nameLabel = options?.label ?? (withBody ? "Title" : "Name")
        nameDialog.check = options?.check ?? null
        nameDialog.problem = ""
        pane.pendingChoice = then
        nameDialog.open()
    }

    NameDialog {
        id: nameDialog
        objectName: "serviceNameDialog"
        onChosen: (name, body) => {
            if (pane.pendingChoice)
                pane.pendingChoice(name, body)
        }
    }

    PlannedLengthDialog { id: plannedLengthDialog }
    SlideTimerDialog { id: slideTimerDialog }

    DeleteConfirm {
        id: deleteDialog
        objectName: "deleteServiceDialog"
        property string forServiceId: ""
        property string forServiceTitle: ""
        title: "Delete \"" + deleteDialog.forServiceTitle + "\"?"
        message: "The songs stay in the library."
        onAccepted: ServiceList.removeService(deleteDialog.forServiceId)
    }

    DeleteConfirm {
        id: removeLiveDialog
        objectName: "removeLiveItemDialog"
        property string serviceId: ""
        property string itemId: ""
        property string itemTitle: ""
        function ask(service: string, item: string, name: string) {
            serviceId = service
            itemId = item
            itemTitle = name
            open()
        }
        title: "Remove \"" + itemTitle + "\" from the service?"
        message: "It's live. What's on screen now stays."
        acceptText: "Remove"
        onAccepted: ServiceList.removeItem(serviceId, itemId)
    }

    // Asks before the file of the item on screen changes (#622).
    LiveQuestionDialog {
        id: itemMediaDialog
        objectName: "itemMediaDialog"
        property string itemId: ""
        property string asked: ""
        property var edit: () => {}
        function run(item: string, question: string, acceptLabel: string, then: var) {
            if (AirGuard.mediaItem !== item) {
                then()
                return
            }
            itemId = item
            asked = question
            acceptText = acceptLabel
            edit = then
            open()
        }
        question: itemId !== "" && AirGuard.mediaItem === itemId ? asked : ""
        details: "It's live. What's on screen now stays until you take a slide live."
        onAccepted: edit()
    }

    VDialog {
        id: checkingSignInDialog
        objectName: "checkingSignInDialog"
        // What to do once the sign-in has been read. It is cleared as soon as the dialog starts
        // to hide, so Cancel still takes effect during a close transition.
        property var whenDone: null
        title: "Checking your Planning Center sign-in…"
        onAboutToHide: whenDone = null
        contentItem: Label {
            text: "It goes on when the check is done. If macOS asks to use the Keychain, allow it."
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
        footer: VDialogFooter {
            VButton {
                text: "Cancel"
                variant: "secondary"
                onClicked: checkingSignInDialog.reject()
            }
            Item { Layout.fillWidth: true }
        }
    }
    Connections {
        target: PlanningCenter
        enabled: checkingSignInDialog.whenDone !== null
        function onLoadingChanged() {
            const action = checkingSignInDialog.whenDone
            checkingSignInDialog.close()
            action()
        }
    }

    ConfirmDialog {
        id: signInFirstDialog
        objectName: "signInFirstDialog"
        title: "Sign in to Planning Center first"
        // Not "add it": a saved sign-in may just be unreadable (a locked Keychain), and Settings says so.
        message: "You need to be signed in to Planning Center to import a plan. Settings shows your account's status and lets you sign in."
        acceptText: "Open Settings"
        onAccepted: pane.planningCenterSettingsRequested()
    }
}
