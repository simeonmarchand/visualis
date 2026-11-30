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

    parent: field
    x: field.width - width
    y: field.height + Theme.xs
    width: 440
    height: Math.min(list.contentHeight, 480) + topPadding + bottomPadding
    padding: Theme.xs
    modal: false
    focus: false
    closePolicy: Popup.CloseOnPressOutsideParent

    // Headers and results in one list, for the keys to walk: {group, label, count} for a
    // header, {group, index, data} for a result.
    readonly property var rows: {
        const groups = [
            { group: "songs", label: "Songs", list: GlobalSearch.songs },
            { group: "media", label: "Media", list: GlobalSearch.media },
            { group: "services", label: "Services", list: GlobalSearch.services },
            { group: "items", label: "Items", list: GlobalSearch.items }
        ]
        const out = []
        for (const g of groups) {
            if (g.list.length === 0)
                continue
            const total = GlobalSearch.totals[g.group] ?? g.list.length
            out.push({ group: g.group, label: g.label,
                       count: total > g.list.length ? g.list.length + " of " + total : "" })
            g.list.forEach((data, index) => out.push({ group: g.group, index: index, data: data }))
        }
        return out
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

        delegate: Item {
            id: row
            required property var modelData
            required property int index
            readonly property bool isHeader: modelData.label !== undefined
            readonly property string objectPrefix: ({ songs: "searchSong", media: "searchMedia",
                                                      services: "searchService", items: "searchItem" })[modelData.group]

            width: ListView.view.width
            implicitHeight: isHeader ? header.implicitHeight : result.implicitHeight

            RowLayout {
                id: header
                visible: row.isHeader
                objectName: row.isHeader ? "searchGroup_" + row.modelData.group : ""
                anchors.fill: parent
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm
                implicitHeight: 24

                Text {
                    Layout.fillWidth: true
                    text: row.modelData.label ?? ""
                    font: Theme.fontSection
                    color: Theme.textSecondary
                }
                Text {
                    objectName: row.isHeader ? "searchCount_" + row.modelData.group : ""
                    text: row.modelData.count ?? ""
                    font: Theme.fontCaption
                    color: Theme.textTertiary
                }
            }

            AbstractButton {
                id: result
                visible: !row.isHeader
                objectName: row.isHeader ? "" : row.objectPrefix + row.modelData.index
                anchors.fill: parent
                implicitHeight: resultRow.implicitHeight + Theme.xs * 2
                focusPolicy: Qt.NoFocus
                hoverEnabled: true

                background: Rectangle {
                    radius: Theme.radiusSm
                    color: result.hovered ? Theme.bgSurfaceHover : "transparent"
                }

                contentItem: RowLayout {
                    id: resultRow
                    spacing: Theme.sm

                    VIcon {
                        Layout.leftMargin: Theme.xs
                        name: row.isHeader ? "" : panel.iconFor(row.modelData)
                        size: 14
                        color: Theme.textSecondary
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0

                        Text {
                            Layout.fillWidth: true
                            text: row.isHeader ? "" : panel.titleOf(row.modelData)
                            font: Theme.fontBody
                            color: Theme.textPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            objectName: "searchSnippet"
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: row.isHeader ? "" : panel.detailOf(row.modelData) ?? ""
                            font: Theme.fontCaption
                            color: Theme.textSecondary
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }
}
