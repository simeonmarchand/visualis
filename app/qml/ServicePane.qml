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
    spacing: 8

    readonly property bool dialogOpen: nameDialog.visible || deleteDialog.visible || pasteDialog.visible || reimportDialog.visible
                                       || backgroundPicker.visible
    // The selected item, if it's an imported song not linked to the library yet (#55).
    readonly property var selectedPlaceholder: {
        const items = ServiceList.items
        const i = ServiceList.selectedIndex
        return i >= 0 && i < items.length && items[i].songPlaceholder ? items[i] : null
    }
    readonly property int rowHeight: 34
    property int dragFrom: -1
    property int dropAt: -1
    property int mediaDropAt: -1   // where dragged media will go in, between rows

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        ComboBox {
            id: picker
            objectName: "servicePicker"
            Layout.fillWidth: true
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === ""
            model: ServiceList.services
            textRole: "title"
            valueRole: "id"
            currentIndex: {
                const list = ServiceList.services
                for (let i = 0; i < list.length; ++i) {
                    if (list[i].id === ServiceList.openId)
                        return i
                }
                return -1
            }
            displayText: ServiceList.openTitle !== "" ? ServiceList.openTitle : "No service open"
            onActivated: ServiceList.openService(currentValue)
        }
        Button {
            id: serviceButton
            text: "Service"
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === ""
            onClicked: serviceMenu.popup(serviceButton, 0, serviceButton.height)
        }
    }

    // The preflight (#100): what's missing or damaged, before the service.
    Label {
        objectName: "preflightSummary"
        Layout.fillWidth: true
        visible: text !== ""
        text: [ServiceList.preflightChecking ? "Checking media\u2026" : "", ServiceList.preflightSummary]
              .filter(t => t !== "").join(" ")
        wrapMode: Text.WordWrap
        color: ServiceList.preflightSummary !== "" ? "#e06060" : "#8b8f96"
    }

    ListView {
        id: list
        objectName: "serviceItems"
        Layout.fillWidth: true
        Layout.fillHeight: true
        clip: true
        model: ServiceList.items
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            readonly property bool isHeader: modelData.kind === "header"
            readonly property bool isLive: modelData.id === LiveState.itemId
            objectName: "serviceItem" + index
            width: ListView.view.width
            height: pane.rowHeight
            color: index === ServiceList.selectedIndex ? "#2f4a6a" : (isHeader ? "#2a2c30" : "transparent")
            opacity: pane.dragFrom === index ? 0.5 : 1

            Rectangle {   // the live item
                width: 4
                height: parent.height
                color: "#d04040"
                visible: row.isLive
            }
            Label {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: warning.visible ? warning.width + 12 : 8
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                text: row.modelData.pcoRemoved ? row.modelData.title + " (removed in Planning Center)"
                      : !row.modelData.songPlaceholder ? row.modelData.title
                      : row.modelData.suggestions.length > 0
                        ? row.modelData.title + " (confirm: " + row.modelData.suggestions[0].title + "?)"
                        : row.modelData.title + " (song not in library)"
                font.bold: row.isHeader
                font.strikeout: row.modelData.pcoRemoved
                font.capitalization: row.isHeader ? Font.AllUppercase : Font.MixedCase
                color: row.isHeader ? "#8b8f96" : (row.modelData.hasSlides ? "#d0d3d8" : "#6b6f76")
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
                anchors.right: parent.right
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: 18
                height: 18
                radius: 9
                color: media ? "#d04040" : "#c98a12"
                z: 1   // over the row's MouseArea, so a click reaches it
                Label { anchors.centerIn: parent; text: "!"; color: "black"; font.bold: true }
                HoverHandler { id: warningHover }
                TapHandler {
                    onTapped: {
                        ServiceList.select(row.index)
                        itemMenu.popup()
                    }
                }
                ToolTip.visible: warningHover.hovered
                ToolTip.text: toolTipText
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

        Rectangle {   // where a dragged item will land
            parent: list.contentItem
            visible: pane.dragFrom >= 0 && pane.dropAt !== pane.dragFrom
            width: list.width
            height: 2
            color: "#4a90e2"
            y: (pane.dropAt + (pane.dropAt > pane.dragFrom ? 1 : 0)) * pane.rowHeight - 1
        }

        Rectangle {   // where dropped media will go in
            parent: list.contentItem
            visible: pane.mediaDropAt >= 0
            width: list.width
            height: 2
            color: "#4a90e2"
            y: pane.mediaDropAt * pane.rowHeight - 1
        }

        DropArea {
            objectName: "serviceMediaDrop"
            anchors.fill: parent
            keys: ["application/x-visualis-media"]
            enabled: ServiceList.openId !== ""
            function rowAt(y) {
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

        Label {
            anchors.centerIn: parent
            width: parent.width - 24
            visible: list.count === 0
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            color: "#8b8f96"
            text: ServiceList.openId === "" ? "Open or create a service." : "Add songs from the library."
        }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 8

        Button {
            objectName: "addSongToService"
            text: "Add song"
            focusPolicy: Qt.NoFocus
            enabled: ServiceList.openId !== "" && SongLibrary.selectedId !== ""
            onClicked: ServiceList.addSong(SongLibrary.selectedId)
        }
        Button {
            id: resolveButton
            objectName: "resolvePlaceholder"
            text: "Resolve…"
            focusPolicy: Qt.NoFocus
            visible: pane.selectedPlaceholder !== null
            onClicked: resolveMenu.popup(resolveButton, 0, resolveButton.height)
        }
        Button {
            id: addButton
            text: "Add…"
            focusPolicy: Qt.NoFocus
            enabled: ServiceList.openId !== ""
            onClicked: addMenu.popup(addButton, 0, addButton.height)
        }
    }

    Label {
        objectName: "serviceReport"
        Layout.fillWidth: true
        visible: text !== ""
        text: ServiceList.report
        wrapMode: Text.WordWrap
        color: "#8b8f96"
    }

    ServiceMenu {
        id: serviceMenu
        objectName: "serviceMenu"
        MenuItem { text: "New service…"; onTriggered: pane.ask("New service", "Service name", false, "", name => ServiceList.createService(name)) }
        MenuItem {
            objectName: "renameService"
            text: "Rename…"
            enabled: serviceMenu.serviceId !== ""
            onTriggered: {
                const serviceId = serviceMenu.serviceId
                pane.ask("Rename service", "Service name", false, serviceMenu.serviceTitle,
                         name => ServiceList.renameService(serviceId, name))
            }
        }
        MenuItem {
            objectName: "reimportService"
            text: "Update from Planning Center…"
            enabled: serviceMenu.serviceImported && !PlanImporter.busy
            onTriggered: {
                const serviceId = serviceMenu.serviceId
                reimportDialog.open()
                PlanImporter.reimport(serviceId)
            }
        }
        MenuSeparator {}
        MenuItem {
            objectName: "checkMedia"
            text: "Check media"
            enabled: serviceMenu.serviceId !== ""
            onTriggered: ServiceList.runPreflight(serviceMenu.serviceId)
        }
        MenuItem {
            objectName: "serviceBackground"
            text: "Default background…"
            enabled: serviceMenu.serviceId !== ""
            onTriggered: {
                const serviceId = serviceMenu.serviceId
                backgroundPicker.pick(serviceMenu.serviceBackgroundId,
                                      id => ServiceList.setServiceBackground(serviceId, id))
            }
        }
        MenuSeparator {}
        MenuItem {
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
    BackgroundPicker {
        id: backgroundPicker
        objectName: "serviceBackgroundPicker"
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
        MenuItem {
            objectName: "addHeader"
            text: "Header…"
            enabled: addMenu.serviceId !== ""
            onTriggered: {
                const serviceId = addMenu.serviceId
                pane.ask("New header", "Header, e.g. Worship", false, "",
                         name => ServiceList.addHeader(serviceId, name))
            }
        }
        MenuItem {
            objectName: "addText"
            text: "Text…"
            enabled: addMenu.serviceId !== ""
            onTriggered: {
                const serviceId = addMenu.serviceId
                pane.ask("New text slide", "Title", true, "",
                         (name, body) => ServiceList.addText(serviceId, name, body))
            }
        }
        MenuItem {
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
            readonly property string chosen: itemMenu.item?.templateId ?? ""
            MenuItem {
                objectName: "itemTemplateOwn"
                text: "The song's own"
                checkable: true
                checked: templateMenu.chosen === ""
                enabled: itemMenu.itemId !== ""
                onTriggered: ServiceList.setItemTemplate(itemMenu.serviceId, itemMenu.itemId, "")
            }
            MenuSeparator {}
            Instantiator {
                model: TemplateLibrary.entries.filter(t => t.kind === "lyrics")
                delegate: MenuItem {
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
        MenuItem {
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
        MenuSeparator {}
        MenuItem {
            objectName: "relinkMedia"
            text: "Relink media…"
            enabled: itemMenu.item?.canRelink ?? false
            onTriggered: {
                const serviceId = itemMenu.serviceId
                const itemId = itemMenu.itemId
                backgroundPicker.pick("", id => ServiceList.relinkItem(serviceId, itemId, id))
            }
        }
        MenuItem {
            objectName: "removeMissingMedia"
            text: itemMenu.item?.kind === "media" ? "Remove missing media" : "Remove missing background"
            enabled: itemMenu.item?.canRelink ?? false
            onTriggered: ServiceList.removeMissingMedia(itemMenu.serviceId, itemMenu.itemId)
        }
        MenuSeparator {}
        MenuItem {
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
            delegate: MenuItem {
                required property int index
                required property var modelData
                objectName: "resolveSuggestion" + index
                text: "Use \u201c" + modelData.title + "\u201d"
                onTriggered: ServiceList.linkSong(resolveMenu.serviceId, resolveMenu.itemId, modelData.id)
            }
            onObjectAdded: (index, object) => resolveMenu.insertItem(index, object)
            onObjectRemoved: (index, object) => resolveMenu.removeItem(object)
        }
        MenuItem {
            objectName: "resolveUseLibrarySong"
            text: SongLibrary.selectedTitle !== "" ? "Use library song \u201c" + SongLibrary.selectedTitle + "\u201d"
                                                   : "Use library song (pick one in the library first)"
            enabled: resolveMenu.itemId !== "" && SongLibrary.selectedId !== ""
            onTriggered: ServiceList.linkSong(resolveMenu.serviceId, resolveMenu.itemId, SongLibrary.selectedId)
        }
        MenuItem {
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
        MenuItem {
            objectName: "resolveLeaveBlank"
            text: "Leave as a blank slide"
            enabled: resolveMenu.itemId !== ""
            onTriggered: ServiceList.leaveBlank(resolveMenu.serviceId, resolveMenu.itemId)
        }
        MenuSeparator {}
        MenuItem {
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
    function ask(title, placeholder, withBody, initial, then) {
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
        standardButtons: Dialog.Ok | Dialog.Cancel
        Label { text: "The songs stay in the library." }
        onAccepted: ServiceList.removeService(deleteDialog.forServiceId)
    }
}
