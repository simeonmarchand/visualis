pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// One search over songs, media, services and items (#160): a popover off the toolbar's
// search field. Not a modal, so it never counts toward Main's dialogOpen: the field keeps the
// focus, and the operator keys are off only while it's typed in. Open (a click or Return)
// never takes anything live; only Show does.
Popup {
    id: panel
    objectName: "searchPanel"

    required property TextField field

    signal leaveRequested()   // out of the field, so the keys drive the output again
    signal songEditRequested(string songId)
    signal showRequested()   // Show mode, before Show takes a result live

    parent: field
    x: field.width - width
    y: field.height + Theme.xs
    width: 440
    height: (rows.length > 0 ? Math.min(list.contentHeight, 480) : emptyLabel.implicitHeight)
            + topPadding + bottomPadding
    margins: Theme.sm   // inside the window
    padding: Theme.xs
    modal: false
    focus: false
    closePolicy: Popup.CloseOnPressOutsideParent

    readonly property var groups: [
        { group: "songs", label: "Songs", list: GlobalSearch.songs },
        { group: "media", label: "Media", list: GlobalSearch.media },
        { group: "services", label: "Services", list: GlobalSearch.services },
        { group: "items", label: "Items", list: GlobalSearch.items }
    ]

    // Every result, group by group: {group, index, data}. The list's sections draw the
    // group headers.
    readonly property var rows: {
        const out = []
        for (const g of groups)
            g.list.forEach((data, index) => out.push({ group: g.group, index: index, data: data }))
        return out
    }

    // The highlighted result: the first after each search, then where Down and Up move it.
    property int current: -1
    onRowsChanged: current = rows.length > 0 ? 0 : -1

    function move(by: int) {
        current = Math.max(0, Math.min(rows.length - 1, current + by))
        list.positionViewAtIndex(current, ListView.Contain)
    }

    // Return: the default action on the highlighted result, for the query as typed now. If
    // the search brings new results, the same result is opened if it's still there.
    function activateCurrent() {
        const highlighted = rows[current]
        GlobalSearch.searchNow()
        const again = highlighted ? rows.findIndex(r => r.group === highlighted.group
                                                        && sameResult(r.data, highlighted.data)) : -1
        const row = rows[again >= 0 ? again : current]
        if (row)
            openResult(row)
    }

    function sameResult(a: var, b: var): bool {
        return a.itemId !== undefined ? a.itemId === b.itemId : a.id === b.id
    }

    // "50 of 132" for a group the cap cut short, else empty.
    function countOf(group: string): string {
        const shown = groups.find(g => g.group === group).list.length
        const total = GlobalSearch.totals[group] ?? shown
        return total > shown ? shown + " of " + total : ""
    }

    // Opens a result without taking it live: a song in Edit, a service as the sidebar opens
    // it, an item selected in its service. Media has no Open yet: #164 decides what a click
    // on library media does.
    function openResult(row: var) {
        if (row.group === "media")
            return
        leaveRequested()
        switch (row.group) {
        case "songs":
            songEditRequested(row.data.id)
            break
        case "services":
            openService(row.data.id)
            break
        case "items":
            if (row.data.serviceId === ServiceList.openId || openService(row.data.serviceId))
                ServiceList.select(openItemIndex(row.data))
            break
        }
    }

    // Where a found item is in the open service, or -1.
    function openItemIndex(data: var): int {
        if (data.serviceId !== ServiceList.openId)
            return -1
        return ServiceList.items.findIndex(i => i.id === data.itemId)
    }

    function canShow(row: var): bool {
        if (row.group === "songs")
            return true
        if (row.group !== "items")
            return false
        const index = openItemIndex(row.data)
        return index >= 0 && ServiceList.items[index].hasSlides
    }

    // Show mode, then live from the first slide, the way a click on that slide in Show
    // takes it: a library song through SongLibrary, a service item through goto_item.
    function show(row: var) {
        leaveRequested()
        showRequested()
        if (row.group === "songs") {
            SongLibrary.select(row.data.id)
            ServiceList.showLibrarySong()
            SongLibrary.goLive(0)
        } else if (canShow(row)) {
            const index = openItemIndex(row.data)
            ServiceList.select(index)
            Commands.run("goto_item", [index, 0])
        }
    }

    // Into the open service, after the selected item, as the sidebar adds them. The panel
    // stays up for the next one.
    function add(row: var) {
        if (row.group === "songs")
            ServiceList.addSong(row.data.id)
        else if (row.group === "media")
            ServiceList.addMedia(ServiceList.openId, row.data.id, row.data.name.replace(/\.[^.]*$/, ""), -1)
    }

    // Every Open of a service comes through here (#163 will make opening only view it).
    function openService(serviceId: string): bool {
        return ServiceList.openService(serviceId)
    }

    // Up while the field is typed in and has something to search for.
    function sync() {
        if (field.activeFocus && field.text !== "")
            open()
        else
            close()
    }
    // A press outside closed it: the operator has moved on, so the field lets go of the keys.
    onClosed: {
        if (field.activeFocus && field.text !== "")
            leaveRequested()
    }
    Connections {
        target: panel.field
        function onActiveFocusChanged() { panel.sync() }
        function onTextChanged() { panel.sync() }
    }

    function iconFor(row: var): string {
        switch (row.group) {
        case "songs": return "music"
        case "media": return row.data.kind === "video" ? "video" : "image"
        case "services": return "list"
        }
        switch (row.data.kind) {
        case "song": return "music"
        case "media": return "image"
        case "text": return "type"
        case "placeholder": return "alert-triangle"
        default: return "layers"
        }
    }

    function titleOf(row: var): string {
        return row.group === "media" ? row.data.name : row.data.title
    }

    function detailOf(row: var): string {
        switch (row.group) {
        case "songs": return row.data.snippet
        case "media": return row.data.details
        case "services": return row.data.date
        }
        return [row.data.serviceTitle, row.data.serviceDate].filter(s => s).join("  ·  ")
    }

    background: Rectangle {
        radius: Theme.radiusMd
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault
    }

    contentItem: ListView {
        id: list
        clip: true
        model: panel.rows
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: VScrollBar {}

        Label {
            id: emptyLabel
            objectName: "searchEmpty"
            width: parent.width
            visible: panel.rows.length === 0
            padding: Theme.sm
            horizontalAlignment: Text.AlignHCenter
            font: Theme.fontCaption
            color: Theme.textSecondary
            text: "No matches"
        }

        section.property: "group"
        section.delegate: RowLayout {
            id: header
            required property string section
            objectName: "searchGroup_" + section
            width: ListView.view.width
            implicitHeight: 24

            Text {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.sm
                text: panel.groups.find(g => g.group === header.section).label
                font: Theme.fontSection
                color: Theme.textSecondary
            }
            Text {
                objectName: "searchCount_" + header.section
                Layout.rightMargin: Theme.sm
                text: panel.countOf(header.section)
                font: Theme.fontCaption
                color: Theme.textTertiary
            }
        }

        delegate: Item {
            id: row
            required property var modelData
            required property int index
            readonly property string objectPrefix: ({ songs: "searchSong", media: "searchMedia",
                                                      services: "searchService", items: "searchItem" })[modelData.group]

            width: ListView.view.width
            implicitHeight: result.implicitHeight

            AbstractButton {
                id: result
                objectName: row.objectPrefix + row.modelData.index
                anchors.fill: parent
                implicitHeight: resultRow.implicitHeight + Theme.xs * 2
                focusPolicy: Qt.NoFocus
                hoverEnabled: true

                onClicked: panel.openResult(row.modelData)

                background: Rectangle {
                    radius: Theme.radiusSm
                    color: row.index === panel.current ? Theme.accentMuted
                         : (result.hovered ? Theme.bgSurfaceHover : "transparent")
                }

                contentItem: RowLayout {
                    id: resultRow
                    spacing: Theme.sm

                    VIcon {
                        Layout.leftMargin: Theme.xs
                        name: panel.iconFor(row.modelData)
                        size: 14
                        color: Theme.textSecondary
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0

                        Text {
                            Layout.fillWidth: true
                            text: panel.titleOf(row.modelData)
                            font: Theme.fontBody
                            color: Theme.textPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            objectName: "searchSnippet"
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: panel.detailOf(row.modelData) ?? ""
                            font: Theme.fontCaption
                            color: Theme.textSecondary
                            elide: Text.ElideRight
                        }
                    }

                    VIconButton {
                        objectName: "searchAdd"
                        visible: row.modelData.group === "songs" || row.modelData.group === "media"
                        enabled: ServiceList.openId !== ""
                        iconName: "plus"
                        iconSize: 14
                        implicitWidth: 22
                        implicitHeight: 22
                        focusPolicy: Qt.NoFocus
                        tooltipText: "Add to service"
                        onClicked: panel.add(row.modelData)
                    }

                    VIconButton {
                        objectName: "searchShow"
                        visible: row.modelData.group === "songs" || row.modelData.group === "items"
                        enabled: panel.canShow(row.modelData)
                        iconName: "play"
                        iconSize: 14
                        implicitWidth: 22
                        implicitHeight: 22
                        focusPolicy: Qt.NoFocus
                        tooltipText: "Show"
                        onClicked: panel.show(row.modelData)
                    }
                }
            }
        }
    }
}
