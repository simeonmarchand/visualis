pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The open service's items (#51): pick, create, rename, and delete services; add the
// library's selected song, headers, and text or blank slides; drag items to reorder
// (Option+Up/Down moves the selected one). Click an item to see its slides. Drop media from
// the media pane to add it where it lands (#99); the item and service menus set backgrounds.
ColumnLayout {
    id: pane
    spacing: Theme.sm

    readonly property bool dialogOpen: nameDialog.visible || deleteDialog.visible || pasteDialog.visible || reimportDialog.visible
                                       || backgroundPicker.visible
    // The selected item, if it's an imported song not linked to the library yet (#55).
    readonly property var selectedPlaceholder: {
        const items = ServiceList.items
        const i = ServiceList.selectedIndex
        return i >= 0 && i < items.length && items[i].songPlaceholder ? items[i] : null
    }
    readonly property int rowHeight: 30
    property int dragFrom: -1
    property int dropAt: -1
    property int mediaDropAt: -1   // where dragged media will go in, between rows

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

    component DarkComboBox: ComboBox {
        id: combo
        implicitHeight: 28
        leftPadding: Theme.sm + 2
        rightPadding: 26
        topPadding: 0
        bottomPadding: 0
        font: Theme.fontBodyMedium
        hoverEnabled: true
        opacity: enabled ? 1.0 : 0.45

        indicator: VIcon {
            x: combo.width - width - Theme.sm
            y: (combo.height - height) / 2
            name: "chevron-down"
            size: 14
            color: combo.hovered || combo.pressed ? Theme.textPrimary : Theme.textSecondary
        }

        contentItem: Text {
            text: combo.displayText
            font: combo.font
            color: combo.currentIndex >= 0 ? Theme.textPrimary : Theme.textSecondary
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: combo.down ? Theme.bgSurfacePressed : (combo.hovered ? Theme.bgSurfaceHover : Theme.bgSurface)
            border.width: 1
            border.color: combo.pressed ? Theme.accent : (combo.hovered ? Theme.borderStrong : Theme.borderDefault)

            Behavior on color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }
        }

        delegate: ItemDelegate {
            id: comboItem
            required property var modelData
            required property int index
            readonly property bool selected: combo.currentIndex === index
            readonly property string labelText: combo.textRole !== "" && modelData && typeof modelData === "object"
                ? String(modelData[combo.textRole] ?? "") : String(modelData ?? "")

            width: ListView.view ? ListView.view.width : combo.width - Theme.sm
            height: 28
            padding: 0
            hoverEnabled: true
            highlighted: combo.highlightedIndex === index

            contentItem: RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm
                spacing: Theme.xs + 2

                VIcon {
                    visible: comboItem.selected
                    name: "check"
                    size: 13
                    color: Theme.accent
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    Layout.fillWidth: true
                    text: comboItem.labelText
                    font: comboItem.selected ? Theme.fontBodyMedium : Theme.fontBody
                    color: comboItem.selected || comboItem.highlighted ? Theme.textPrimary : Theme.textSecondary
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
            }

            background: Rectangle {
                radius: Theme.radiusSm
                color: comboItem.selected ? Theme.accentMuted
                     : (comboItem.highlighted ? Theme.bgSurfaceHover : "transparent")
            }
        }

        popup: Popup {
            id: popupBox
            x: Math.min(0, combo.width - width)
            y: combo.height + 2
            width: Math.max(combo.width, 180)
            implicitHeight: Math.min(260, popupList.contentHeight + topPadding + bottomPadding)
            margins: Theme.sm
            padding: Theme.xs

            contentItem: ListView {
                id: popupList
                clip: true
                implicitHeight: contentHeight
                model: popupBox.visible ? combo.delegateModel : null
                currentIndex: combo.highlightedIndex
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: VScrollBar {}
            }

            background: Rectangle {
                radius: Theme.radiusMd
                color: Theme.bgElevated
                border.width: 1
                border.color: Theme.borderDefault
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.topMargin: Theme.sm
        spacing: Theme.xs + 2

        DarkComboBox {
            id: picker
            objectName: "servicePicker"
            Layout.fillWidth: true
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === ""
            model: ServiceList.services
            textRole: "title"
            valueRole: "id"
            function openServiceIndex(): int {
                const items = ServiceList.services
                for (let i = 0; i < items.length; ++i) {
                    if (items[i].id === ServiceList.openId)
                        return i
                }
                return -1
            }
            currentIndex: openServiceIndex()
            displayText: ServiceList.openTitle !== "" ? ServiceList.openTitle : "No service open"
            onActivated: {
                ServiceList.openService(currentValue)
                currentIndex = Qt.binding(picker.openServiceIndex)
            }
        }

        VIconButton {
            id: serviceButton
            iconName: "more-horizontal"
            compact: true
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === ""
            tooltipText: "Service options"
            onClicked: serviceMenu.popup(serviceButton, 0, serviceButton.height + 2)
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
        model: ServiceList.items
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: VScrollBar {}

        delegate: Item {
            id: row
            required property var modelData
            required property int index
            readonly property bool isHeader: modelData.kind === "header"
            readonly property bool isLive: modelData.id === LiveState.itemId
            readonly property bool isSelected: index === ServiceList.selectedIndex
            objectName: "serviceItem" + index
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

            // Direct child of serviceItem<index> (expected by tst_operator's removed-item check).
            Label {
                anchors.left: row.isHeader ? rowBg.left : kindIcon.right
                anchors.leftMargin: row.isHeader ? Theme.sm + 2 : Theme.xs + 3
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
                objectName: "itemWarning" + row.index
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
                        ServiceList.select(row.index)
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
                        ServiceList.moveItem(pane.dragFrom, pane.dropAt)
                        pane.dragFrom = -1
                        pane.dropAt = -1
                    } else {
                        ServiceList.select(row.index)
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
                if (media)
                    ServiceList.addMedia(ServiceList.openId, media.assetId, media.mediaTitle, rowAt(drop.y))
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
                text: ServiceList.openId === "" ? "Open or create a service." : "Add songs from the library."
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

    ServiceMenu {
        id: serviceMenu
        objectName: "serviceMenu"
        DarkMenuItem { text: "New service…"; onTriggered: pane.ask("New service", "Service name", false, "", name => ServiceList.createService(name)) }
        DarkMenuItem {
            objectName: "renameService"
            text: "Rename…"
            enabled: serviceMenu.serviceId !== ""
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
            enabled: serviceMenu.serviceId !== ""
            onTriggered: ServiceList.runPreflight(serviceMenu.serviceId)
        }
        DarkMenuItem {
            objectName: "serviceBackground"
            text: "Default background…"
            enabled: serviceMenu.serviceId !== ""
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
            enabled: serviceMenu.serviceId !== ""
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
                text: "The song's own"
                checkable: true
                checked: templateMenu.chosen === ""
                enabled: itemMenu.itemId !== ""
                onTriggered: ServiceList.setItemTemplate(itemMenu.serviceId, itemMenu.itemId, "")
            }
            DarkMenuSeparator {}
            Instantiator {
                model: TemplateLibrary.entries.filter(t => t.kind === "lyrics")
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
    function ask(title: string, placeholder: string, withBody: bool, initial: string, then: var) {
        nameDialog.title = title
        nameDialog.placeholder = placeholder
        nameDialog.withBody = withBody
        nameDialog.initialName = initial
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
}
