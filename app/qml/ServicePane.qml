pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The open service's items (#51): add the library's selected song, headers, and text or
// blank slides; drag items to reorder (Option+Up/Down moves the selected one). Click an item
// to see its slides. Drop media from the media pane to add it where it lands (#99); the item
// and service menus set backgrounds. The service menu opens from the sidebar's rows (#157).
ColumnLayout {
    id: pane
    spacing: Theme.sm

    readonly property bool dialogOpen: nameDialog.visible || deleteDialog.visible || pasteDialog.visible || reimportDialog.visible
                                       || backgroundPicker.visible || planPicker.visible || signInFirstDialog.visible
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
    property int mediaDropAt: -1   // the row dragged media will go in before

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

    // An item dropped just above a header lands in the section before it. If that section is
    // folded, unfold it, so the item doesn't vanish.
    function unfoldAround(index: int) {
        const items = ServiceList.items
        if (index < 0 || index >= items.length || items[index].kind === "header")
            return
        for (let i = index - 1; i >= 0; --i) {
            if (items[i].kind === "header") {
                if (ServiceList.collapsed.includes(items[i].id))
                    ServiceList.setCollapsed(items[i].id, false)
                return
            }
        }
    }

    function iconForKind(kind: string): string {
        switch (kind) {
        case "song": return "music"
        case "media": return "image"
        case "text": return "type"
        case "placeholder": return "alert-triangle"
        default: return "layers"
        }
    }

    component DarkMenuItem: MenuItem {
        id: menuItem
        implicitWidth: 220
        implicitHeight: 28
        leftPadding: Theme.sm + 2
        rightPadding: Theme.sm + 2
        topPadding: 0
        bottomPadding: 0
        font: Theme.fontBody
        opacity: enabled ? 1.0 : 0.45

        indicator: VIcon {
            x: Theme.sm
            y: (menuItem.height - height) / 2
            visible: menuItem.checkable && menuItem.checked
            name: "check"
            size: 13
            color: Theme.accent
        }

        contentItem: Text {
            leftPadding: menuItem.checkable ? 18 : 0
            text: menuItem.text
            font: menuItem.font
            color: menuItem.highlighted ? Theme.textPrimary : Theme.textSecondary
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: menuItem.highlighted ? Theme.bgSurfaceHover : "transparent"
        }
    }

    component DarkMenuSeparator: MenuSeparator {
        padding: 0
        topPadding: Theme.xs
        bottomPadding: Theme.xs
        contentItem: Rectangle {
            implicitWidth: 180
            implicitHeight: 1
            color: Theme.borderSubtle
        }
    }

    // The preflight (#100): what's missing or damaged, before the service.
    Rectangle {
        id: preflightCard
        objectName: "preflightSummary"
        readonly property string text: [ServiceList.preflightChecking ? "Checking media\u2026" : "", ServiceList.preflightSummary]
                                       .filter(t => t !== "").join(" ")
        readonly property bool hasProblems: ServiceList.preflightSummary !== ""
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        visible: text !== ""
        implicitHeight: preflightRow.implicitHeight + Theme.sm + 2
        radius: Theme.radiusSm
        color: hasProblems ? Theme.liveMuted : Theme.cuedMuted
        border.width: 1
        border.color: hasProblems ? Qt.rgba(Theme.live.r, Theme.live.g, Theme.live.b, 0.4)
                                  : Qt.rgba(Theme.cued.r, Theme.cued.g, Theme.cued.b, 0.35)

        RowLayout {
            id: preflightRow
            anchors.fill: parent
            anchors.leftMargin: Theme.sm
            anchors.rightMargin: Theme.sm
            anchors.topMargin: Theme.xs + 1
            anchors.bottomMargin: Theme.xs + 1
            spacing: Theme.xs + 2

            VIcon {
                name: preflightCard.hasProblems ? "alert-circle" : "refresh-cw"
                size: 13
                color: preflightCard.hasProblems ? Theme.live : Theme.cued
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 1
            }

            Label {
                Layout.fillWidth: true
                text: preflightCard.text
                wrapMode: Text.WordWrap
                font: Theme.fontCaption
                color: preflightCard.hasProblems ? Theme.live : Theme.cued
            }
        }
    }

    ListView {
        id: list
        objectName: "serviceItems"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        model: pane.rows
        boundsBehavior: Flickable.StopAtBounds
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

            // Inset macOS-style rounded row backdrop.
            Rectangle {
                id: rowBg
                anchors.fill: parent
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm
                anchors.topMargin: 1
                anchors.bottomMargin: 1
                radius: Theme.radiusSm
                color: row.isSelected ? Theme.accentMuted
                     : (rowHover.hovered ? Theme.bgSurfaceHover
                     : (row.isHeader ? Theme.bgSurface : "transparent"))

                Behavior on color {
                    ColorAnimation {
                        duration: Theme.durationFast
                        easing.type: Theme.easingType
                    }
                }
            }

            // Live item 3px crimson indicator bar.
            Rectangle {
                anchors.left: rowBg.left
                anchors.leftMargin: 2
                anchors.top: rowBg.top
                anchors.bottom: rowBg.bottom
                anchors.topMargin: 4
                anchors.bottomMargin: 4
                width: 3
                radius: Theme.radiusPill
                color: Theme.live
                visible: row.isLive
            }

            // Leading kind icon (hidden on section headers).
            VIcon {
                id: kindIcon
                visible: !row.isHeader
                anchors.left: rowBg.left
                anchors.leftMargin: Theme.sm + 2
                anchors.verticalCenter: parent.verticalCenter
                name: pane.iconForKind(row.modelData.kind)
                size: 13
                color: row.modelData.kind === "placeholder" ? Theme.cued
                     : (row.isLive ? Theme.live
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
                    anchors.centerIn: parent
                    name: row.isCollapsed ? "chevron-right" : "chevron-down"
                    size: 13
                    color: collapseHover.hovered ? Theme.textPrimary : Theme.textTertiary
                }
                HoverHandler { id: collapseHover }
                TapHandler {
                    onTapped: ServiceList.setCollapsed(row.modelData.id, !row.isCollapsed)
                }
            }

            // Direct child of serviceItem<itemIndex> (expected by tst_operator's removed-item check).
            Label {
                anchors.left: row.isHeader ? collapseToggle.right : kindIcon.right
                anchors.leftMargin: row.isHeader ? Theme.xs : Theme.xs + 3
                anchors.right: warning.visible ? warning.left : rowBg.right
                anchors.rightMargin: Theme.sm
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: row.modelData.pcoRemoved ? row.modelData.title + " (removed in Planning Center)"
                      : !row.modelData.songPlaceholder ? row.modelData.title
                      : row.modelData.suggestions.length > 0
                        ? row.modelData.title + " (confirm: " + row.modelData.suggestions[0].title + "?)"
                        : row.modelData.title + " (song not in library)"
                font.pixelSize: row.isHeader ? Theme.fontSizeSection : Theme.fontSizeBody
                font.weight: row.isHeader ? Font.Bold : (row.isSelected || row.isLive ? Font.Medium : Font.Normal)
                font.letterSpacing: row.isHeader ? Theme.letterSpacingSection : 0
                font.strikeout: row.modelData.pcoRemoved
                font.capitalization: row.isHeader ? Font.AllUppercase : Font.MixedCase
                color: row.isHeader ? Theme.textTertiary
                     : (row.modelData.pcoRemoved ? Theme.textTertiary
                     : (row.isSelected || row.isLive || rowHover.hovered ? Theme.textPrimary
                     : (row.modelData.hasSlides ? Theme.textPrimary : Theme.textSecondary)))
            }

            // It shows, but not as asked (#93): a missing template, a bad override. Red when
            // the preflight found its media missing or damaged (#100); click it to fix that.
            Rectangle {
                id: warning
                objectName: "itemWarning" + row.itemIndex
                readonly property bool media: row.modelData.mediaWarnings !== ""
                readonly property string toolTipText: [row.modelData.mediaWarnings, row.modelData.warnings]
                                                      .filter(w => w !== "").join("\n")
                visible: toolTipText !== ""
                anchors.right: rowBg.right
                anchors.rightMargin: Theme.xs + 2
                anchors.verticalCenter: parent.verticalCenter
                width: 18
                height: 18
                radius: Theme.radiusPill
                color: media ? Theme.live : Theme.cued
                z: 1   // over the row's MouseArea, so a click reaches it

                Label {
                    anchors.centerIn: parent
                    text: "!"
                    font.pixelSize: Theme.fontSizeCaption
                    font.weight: Font.Bold
                    color: Theme.canvasBlack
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
                        if (ServiceList.moveItem(pane.rows[pane.dragFrom].itemIndex, to))
                            pane.unfoldAround(to)
                        pane.dragFrom = -1
                        pane.dropAt = -1
                    } else {
                        ServiceList.pick(row.itemIndex)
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

        // Clean 2px accent insertion line with end-cap dot for dragged media drop.
        Item {
            parent: list.contentItem
            visible: pane.mediaDropAt >= 0
            x: Theme.sm
            width: Math.max(0, list.width - Theme.sm * 2)
            height: 6
            y: pane.mediaDropAt * pane.rowHeight - 3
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

        DropArea {
            objectName: "serviceMediaDrop"
            anchors.fill: parent
            keys: ["application/x-visualis-media"]
            enabled: ServiceList.openId !== ""
            function rowAt(y: real): int {
                return Math.max(0, Math.min(list.count, Math.round((y + list.contentY) / pane.rowHeight)))
            }
            onPositionChanged: drag => pane.mediaDropAt = rowAt(drag.y)
            onExited: pane.mediaDropAt = -1
            onDropped: drop => {
                const media = drop.source as MediaDrag
                const at = pane.itemIndexAt(rowAt(drop.y))
                if (media && ServiceList.addMedia(ServiceList.openId, media.assetId, media.mediaTitle, at))
                    pane.unfoldAround(at)
                pane.mediaDropAt = -1
                drop.accept()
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
        Layout.bottomMargin: serviceReportLabel.visible ? 0 : Theme.sm
        spacing: Theme.xs + 2

        VButton {
            objectName: "addSongToService"
            Layout.fillWidth: true
            text: "Add song"
            iconName: "plus"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            enabled: ServiceList.openId !== "" && SongLibrary.selectedId !== ""
            onClicked: ServiceList.addSong(SongLibrary.selectedId)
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
            tooltipText: "Add header, text, or blank slide"
            onClicked: addMenu.popup(addButton, 0, addButton.height + 2)
        }
    }

    Label {
        id: serviceReportLabel
        objectName: "serviceReport"
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: Theme.sm
        visible: text !== ""
        text: ServiceList.report
        wrapMode: Text.WordWrap
        font: Theme.fontCaption
        color: Theme.textSecondary
    }

    // The sidebar's service rows (#157) open this menu for their service.
    function popupServiceMenu(serviceId: string) {
        serviceMenu.forServiceId = serviceId
        serviceMenu.popup()
    }

    function newService() {
        pane.ask("New service", "Service name", false, "", name => ServiceList.createService(name))
    }

    // Settings at the Planning Center tab, for signing in before an import (#262).
    signal planningCenterSettingsRequested()

    // Every Planning Center import starts here (#262). Signed out, it says why instead of
    // doing nothing.
    function importFromPlanningCenter() {
        if (PlanningCenter.signedIn)
            planPicker.open()
        else
            signInFirstDialog.open()
    }

    // The sidebar's Services + (#262): a blank service or a Planning Center import.
    function popupNewServiceMenu() {
        newServiceMenu.popup()
    }

    ServiceMenu {
        id: newServiceMenu
        objectName: "newServiceMenu"
        DarkMenuItem {
            objectName: "newServiceItem"
            text: "New service…"
            onTriggered: pane.newService()
        }
        DarkMenuItem {
            objectName: "newServiceImport"
            text: "Import from Planning Center…"
            onTriggered: pane.importFromPlanningCenter()
        }
    }

    ServiceMenu {
        id: serviceMenu
        objectName: "serviceMenu"
        DarkMenuItem {
            objectName: "openService"
            text: "Open"
            enabled: serviceMenu.serviceId !== "" && !serviceMenu.serviceIsOpen
            onTriggered: ServiceList.openService(serviceMenu.serviceId)
        }
        DarkMenuItem { text: "New service…"; onTriggered: pane.newService() }
        DarkMenuItem {
            objectName: "importFromPlanningCenter"
            text: "Import from Planning Center…"
            onTriggered: pane.importFromPlanningCenter()
        }
        DarkMenuSeparator {}
        DarkMenuItem {
            objectName: "renameService"
            text: "Rename…"
            enabled: serviceMenu.serviceIsOpen
            onTriggered: {
                const serviceId = serviceMenu.serviceId
                pane.ask("Rename service", "Service name", false, serviceMenu.serviceTitle,
                         name => ServiceList.renameService(serviceId, name))
            }
        }
        DarkMenuItem {
            objectName: "reimportService"
            text: "Update from Planning Center…"
            enabled: serviceMenu.serviceImported && !PlanImporter.busy
            onTriggered: {
                const serviceId = serviceMenu.serviceId
                reimportDialog.open()
                PlanImporter.reimport(serviceId)
            }
        }
        DarkMenuSeparator {}
        DarkMenuItem {
            objectName: "checkMedia"
            text: "Check media"
            enabled: serviceMenu.serviceIsOpen
            onTriggered: ServiceList.runPreflight(serviceMenu.serviceId)
        }
        DarkMenuItem {
            objectName: "serviceBackground"
            text: "Default background…"
            enabled: serviceMenu.serviceIsOpen
            onTriggered: {
                const serviceId = serviceMenu.serviceId
                backgroundPicker.pick(serviceMenu.serviceBackgroundId,
                                      id => ServiceList.setServiceBackground(serviceId, id))
            }
        }
        DarkMenuSeparator {}
        DarkMenuItem {
            objectName: "deleteService"
            text: "Delete…"
            enabled: serviceMenu.serviceIsOpen
            onTriggered: {
                deleteDialog.forServiceId = serviceMenu.serviceId
                deleteDialog.forServiceTitle = serviceMenu.serviceTitle
                deleteDialog.open()
            }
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
        DarkMenuItem {
            objectName: "addHeader"
            text: "Header…"
            enabled: addMenu.serviceId !== ""
            onTriggered: {
                const serviceId = addMenu.serviceId
                pane.ask("New header", "Header, e.g. Worship", false, "",
                         name => ServiceList.addHeader(serviceId, name))
            }
        }
        DarkMenuItem {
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
        DarkMenuItem {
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
        DarkMenuItem {
            objectName: "addBlank"
            text: "Blank slide"
            enabled: addMenu.serviceId !== ""
            onTriggered: ServiceList.addText(addMenu.serviceId, "Blank", "")
        }
    }

    ServiceMenu {
        id: itemMenu
        objectName: "itemMenu"
        forItem: true
        // The template for this service only (#95); the song keeps its own.
        Menu {
            id: templateMenu
            objectName: "itemTemplateMenu"
            title: "Template"
            padding: Theme.xs
            readonly property string chosen: itemMenu.item?.templateId ?? ""

            background: Rectangle {
                implicitWidth: 200
                radius: Theme.radiusMd
                color: Theme.bgElevated
                border.width: 1
                border.color: Theme.borderDefault
            }

            DarkMenuItem {
                objectName: "itemTemplateOwn"
                text: itemMenu.item?.kind === "scripture" ? "The reading's default" : "The song's own"
                checkable: true
                checked: templateMenu.chosen === ""
                enabled: itemMenu.itemId !== ""
                onTriggered: ServiceList.setItemTemplate(itemMenu.serviceId, itemMenu.itemId, "")
            }
            DarkMenuSeparator {}
            Instantiator {
                // A reading's own kind, so its attribution has a region to go in.
                model: {
                    const kind = itemMenu.item?.kind === "scripture" ? "scripture" : "lyrics"
                    return TemplateLibrary.entries.filter(t => t.kind === kind)
                }
                delegate: DarkMenuItem {
                    required property var modelData
                    text: modelData.name
                    checkable: true
                    checked: templateMenu.chosen === modelData.id
                    enabled: itemMenu.itemId !== ""
                    onTriggered: ServiceList.setItemTemplate(itemMenu.serviceId, itemMenu.itemId, modelData.id)
                }
                onObjectAdded: (index, object) => templateMenu.insertItem(index + 2, object)
                onObjectRemoved: (index, object) => templateMenu.removeItem(object)
            }
        }
        // Over the song's and its groups' own, for this service only (#99).
        DarkMenuItem {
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
        // The item's own media is missing or damaged (#100). A song's or group's own background
        // is changed in the song editor.
        DarkMenuSeparator {}
        DarkMenuItem {
            objectName: "relinkMedia"
            text: "Relink media…"
            enabled: itemMenu.item?.canRelink ?? false
            onTriggered: {
                const serviceId = itemMenu.serviceId
                const itemId = itemMenu.itemId
                backgroundPicker.pick("", id => ServiceList.relinkItem(serviceId, itemId, id))
            }
        }
        DarkMenuItem {
            objectName: "removeMissingMedia"
            text: itemMenu.item?.kind === "media" ? "Remove missing media" : "Remove missing background"
            enabled: itemMenu.item?.canRelink ?? false
            onTriggered: ServiceList.removeMissingMedia(itemMenu.serviceId, itemMenu.itemId)
        }
        DarkMenuSeparator {}
        DarkMenuItem {
            objectName: "removeServiceItem"
            text: "Remove from service"
            enabled: itemMenu.itemId !== ""
            onTriggered: ServiceList.removeItem(itemMenu.serviceId, itemMenu.itemId)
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
            delegate: DarkMenuItem {
                required property int index
                required property var modelData
                objectName: "resolveSuggestion" + index
                text: "Use \u201c" + modelData.title + "\u201d"
                onTriggered: ServiceList.linkSong(resolveMenu.serviceId, resolveMenu.itemId, modelData.id)
            }
            onObjectAdded: (index, object) => resolveMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => resolveMenu.removeItem(object)
        }
        DarkMenuItem {
            objectName: "resolveUseLibrarySong"
            text: SongLibrary.selectedTitle !== "" ? "Use library song \u201c" + SongLibrary.selectedTitle + "\u201d"
                                                   : "Use library song (pick one in the library first)"
            enabled: resolveMenu.itemId !== "" && SongLibrary.selectedId !== ""
            onTriggered: ServiceList.linkSong(resolveMenu.serviceId, resolveMenu.itemId, SongLibrary.selectedId)
        }
        DarkMenuItem {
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
        DarkMenuItem {
            objectName: "resolveLeaveBlank"
            text: "Leave as a blank slide"
            enabled: resolveMenu.itemId !== ""
            onTriggered: ServiceList.leaveBlank(resolveMenu.serviceId, resolveMenu.itemId)
        }
        DarkMenuSeparator {}
        DarkMenuItem {
            objectName: "removePlaceholderItem"
            text: "Remove from service"
            enabled: resolveMenu.itemId !== ""
            onTriggered: ServiceList.removeItem(resolveMenu.serviceId, resolveMenu.itemId)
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
    // `options`: {label, check} as NameDialog's nameLabel and check; both optional.
    function ask(title: string, placeholder: string, withBody: bool, initial: string, then: var, options: var) {
        nameDialog.title = title
        nameDialog.placeholder = placeholder
        nameDialog.withBody = withBody
        nameDialog.initialName = initial
        nameDialog.nameLabel = options?.label ?? (withBody ? "Title" : "Name")
        nameDialog.check = options?.check ?? null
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

    Dialog {
        id: deleteDialog
        objectName: "deleteServiceDialog"
        property string forServiceId: ""
        property string forServiceTitle: ""
        title: "Delete \"" + deleteDialog.forServiceTitle + "\"?"
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        padding: Theme.lg
        implicitWidth: 340

        Overlay.modal: Rectangle {
            color: Theme.scrim
        }

        background: Rectangle {
            radius: Theme.radiusLg
            color: Theme.bgElevated
            border.width: 1
            border.color: Theme.borderDefault
        }

        header: Item {
            implicitHeight: deleteTitle.implicitHeight + Theme.lg + Theme.xs
            Label {
                id: deleteTitle
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: Theme.lg
                anchors.rightMargin: Theme.lg
                anchors.topMargin: Theme.lg
                text: deleteDialog.title
                font: Theme.fontTitle
                color: Theme.textPrimary
                wrapMode: Text.WordWrap
            }
        }

        contentItem: Label {
            text: "The songs stay in the library."
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }

        footer: Item {
            implicitHeight: deleteActions.implicitHeight + Theme.lg
            RowLayout {
                id: deleteActions
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: Theme.lg
                anchors.rightMargin: Theme.lg
                anchors.bottomMargin: Theme.lg
                spacing: Theme.sm

                Item { Layout.fillWidth: true }
                VButton {
                    text: "Cancel"
                    variant: "ghost"
                    onClicked: deleteDialog.reject()
                }
                VButton {
                    text: "Delete"
                    variant: "danger"
                    onClicked: deleteDialog.accept()
                }
            }
        }

        onAccepted: ServiceList.removeService(deleteDialog.forServiceId)
    }

    Dialog {
        id: signInFirstDialog
        objectName: "signInFirstDialog"
        title: "Sign in to Planning Center first"
        modal: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        padding: Theme.lg
        implicitWidth: 340

        Overlay.modal: Rectangle {
            color: Theme.scrim
        }

        background: Rectangle {
            radius: Theme.radiusLg
            color: Theme.bgElevated
            border.width: 1
            border.color: Theme.borderDefault
        }

        header: Item {
            implicitHeight: signInTitle.implicitHeight + Theme.lg + Theme.xs
            Label {
                id: signInTitle
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.leftMargin: Theme.lg
                anchors.rightMargin: Theme.lg
                anchors.topMargin: Theme.lg
                text: signInFirstDialog.title
                font: Theme.fontTitle
                color: Theme.textPrimary
                wrapMode: Text.WordWrap
            }
        }

        contentItem: Label {
            text: "Importing a plan needs your Planning Center account. Add it in Settings."
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }

        footer: Item {
            implicitHeight: signInActions.implicitHeight + Theme.lg
            RowLayout {
                id: signInActions
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: Theme.lg
                anchors.rightMargin: Theme.lg
                anchors.bottomMargin: Theme.lg
                spacing: Theme.sm

                Item { Layout.fillWidth: true }
                VButton {
                    text: "Cancel"
                    variant: "ghost"
                    onClicked: signInFirstDialog.reject()
                }
                VButton {
                    objectName: "openPlanningCenterSettings"
                    text: "Open Settings"
                    variant: "primary"
                    onClicked: signInFirstDialog.accept()
                }
            }
        }

        onAccepted: pane.planningCenterSettingsRequested()
    }
}
