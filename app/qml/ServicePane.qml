pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The open service's items (#51): add the library's selected song, headers, and text or
// blank slides; drag items to reorder (Option+Up/Down moves the selected one). Click an item
// to see its slides. Drop media or a song from the library to add it at the drop position
// (#99, #263), or drop a file on an item that can show it (#622).
// The service menu opens from the sidebar's rows (#157).
ColumnLayout {
    id: pane
    spacing: Theme.sm

    required property ItemActions actions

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
    readonly property int libraryDropAt: dropArea.insertRow   // the row something dragged in will go in before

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

    // The preflight (#100): what's missing or damaged, before the service. A file that is still in iCloud is
    // only late (#631), so it is a warning.
    VCallout {
        objectName: "preflightSummary"
        readonly property bool hasProblems: ServiceList.preflightSummary !== ""
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        visible: text !== ""
        compact: true
        tone: hasProblems ? "danger" : "warning"
        icon: hasProblems ? "alert-circle" : ServiceList.preflightChecking ? "refresh-cw" : "cloud"
        text: [ServiceList.preflightChecking ? "Checking media\u2026" : "", ServiceList.preflightSummary,
               ServiceList.preflightWaiting]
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
                onRequested: pane.actions.removeItem(ServiceList.openId, row.modelData.id, row.modelData.title)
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
            // This item would get the file that's dragged over it.
            Rectangle {
                visible: dropArea.fileRow === row.index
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
                property real pressY: 0
                onPressed: mouse => {
                    pressY = mouse.y
                    pane.forceActiveFocus()   // out of the search field, so keys drive slides again
                }
                onPositionChanged: mouse => {
                    if (pane.dragFrom < 0 && Math.abs(mouse.y - pressY) < 6)
                        return
                    pane.dragFrom = row.index
                    const y = mapToItem(list.contentItem, mouse.x, mouse.y).y
                    pane.dropAt = Math.max(0, Math.min(list.count - 1, Math.floor(y / pane.rowHeight)))
                }
                onReleased: {
                    if (pane.dragFrom >= 0) {
                        const to = pane.moveTarget(pane.dragFrom, pane.dropAt)
                        ServiceList.moveItem(pane.rows[pane.dragFrom].itemIndex, to)
                        pane.dragFrom = -1
                        pane.dropAt = -1
                    } else {
                        ServiceList.pick(row.itemIndex)
                        DeleteKey.pick(deleteTarget)
                    }
                }
                onCanceled: {
                    pane.dragFrom = -1
                    pane.dropAt = -1
                }
            }

            // A right-click picks the item, so the menu and the Delete key act on the same one.
            MenuTarget {
                anchors.fill: parent
                key: "item:" + row.modelData.id
                markInset: 1
                markSideInset: Theme.sm
                menuFor: () => {
                    pane.forceActiveFocus()
                    ServiceList.selectForMenu(row.itemIndex)
                    DeleteKey.pick(deleteTarget)
                    return row.modelData.kind === "header" ? headerMenu
                         : row.modelData.songPlaceholder ? resolveMenu : itemMenu
                }
            }
        }

        // This is behind the rows, so it covers only the empty space.
        MenuTarget {
            parent: list
            anchors.fill: parent
            z: -1
            key: "space:service"
            menuFor: () => {
                pane.forceActiveFocus()
                return ServiceList.openId !== "" ? spaceMenu : null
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

        ServiceDropArea {
            id: dropArea
            objectName: "serviceLibraryDrop"
            anchors.fill: parent
            enabled: ServiceList.openId !== ""
            rows: pane.rows
            rowHeight: pane.rowHeight
            scrollY: list.contentY
            itemIndexAt: pane.itemIndexAt
            onItemFileDropped: (item, edit) => pane.actions.changeItemFile(item, edit)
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
            onClicked: pane.actions.addSong()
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
    function serviceMenuFor(serviceId: string): VMenu {
        serviceMenu.forServiceId = serviceId
        return serviceMenu
    }

    // Used by the menu's Delete… and by the Delete key on a service's row (#557).
    function askDeleteService(serviceId: string, title: string) {
        deleteDialog.forServiceId = serviceId
        deleteDialog.forServiceTitle = title
        deleteDialog.open()
    }

    function newService() {
        pane.actions.ask("New service", "Service name", false, "", name => {
            if (ServiceList.createService(name))
                pane.serviceCreated()
            else
                pane.actions.refuseName(ServiceList.report)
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

    // What the menus offer as New service… and Import from Planning Center… (#262).
    Connections {
        target: pane.actions
        function onNewServiceRequested() { pane.newService() }
        function onImportRequested() { pane.importFromPlanningCenter() }
    }

    // The menus of the selected item. A right-click selects the item first.
    ItemMenu {
        id: itemMenu
        objectName: "itemMenu"
        actions: pane.actions
    }
    ResolveMenu {
        id: resolveMenu
        objectName: "resolveMenu"
        actions: pane.actions
    }
    HeaderMenu {
        id: headerMenu
        objectName: "headerMenu"
        actions: pane.actions
    }
    AddItemMenu {
        id: addMenu
        objectName: "addMenu"
        actions: pane.actions
    }
    AddItemMenu {
        id: spaceMenu
        objectName: "serviceSpaceMenu"
        actions: pane.actions
        forSpace: true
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
                pane.actions.ask("Rename service", "Service name", false, serviceMenu.serviceTitle,
                                 name => ServiceList.renameService(serviceId, name))
            }
        }
        VMenuItem {
            objectName: "reimportService"
            text: "Update from Planning Center…"
            offered: serviceMenu.serviceImported
            enabled: !PlanImporter.busy
            onTriggered: pane.updateFromPlanningCenter(serviceMenu.serviceId)
        }
        VMenuItem {
            objectName: "refreshScripture"
            text: "Refresh scripture"
            enabled: serviceMenu.forService && ApiBibles.available
            onTriggered: ApiBibles.refreshService(serviceMenu.serviceId)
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
                pane.actions.backgroundPicker.pick(serviceMenu.serviceBackgroundId,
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
        VMenuSeparator {}
        VMenuItem {
            objectName: "deleteService"
            text: "Delete…"
            enabled: serviceMenu.forService
            onTriggered: pane.askDeleteService(serviceMenu.serviceId, serviceMenu.serviceTitle)
        }
    }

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

    DeleteConfirm {
        id: deleteDialog
        objectName: "deleteServiceDialog"
        property string forServiceId: ""
        property string forServiceTitle: ""
        title: "Delete \"" + deleteDialog.forServiceTitle + "\"?"
        message: "The songs stay in the library."
        onAccepted: ServiceList.removeService(deleteDialog.forServiceId)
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
