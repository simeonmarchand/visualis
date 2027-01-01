pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// One search over the libraries (#160, #183): a reading (#206), songs, verses (#239) and media, best match first. A popover
// off the toolbar's search field. Not a modal, so it never counts toward Main's dialogOpen: the field keeps the
// focus, and the operator keys are off only while it's typed in. Open (a click or Return)
// never takes anything live. Only Show live does. With nothing typed, it lists the most recently
// looked-up passages (#416).
Popup {
    id: panel
    objectName: "searchPanel"

    required property TextField field

    signal leaveRequested()   // out of the field, so the keys drive the output again
    signal songEditRequested(string songId)
    signal showRequested()   // Show mode, before Show live takes a result live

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

    // Show live closes the panel on the first click of a double-click. The second click would then
    // land on the item under the panel, such as a slide tile (#493).
    SecondClickGuard { popup: panel }

    // A query that reads as a reference comes first (#206): it's what the operator meant,
    // unless a song has exactly that title ("Psalm 23"), so Return opens the song.
    // Sermons join as rows here once GlobalSearch has them.
    readonly property bool _songTitled: GlobalSearch.songs.length > 0
        && _plain(GlobalSearch.songs[0].title) === _plain(field.text)
    function _plain(s: string): string { return s.trim().replace(/\s+/g, " ").toLowerCase() }
    // What doesn't change about a group: `prefix` names its rows for tests, `icon` is its rows'
    // icon (media picks by kind) and `scripture` rows go into a service as a Scripture item.
    // Apart from `groups`, so a lookup doesn't depend on the results.
    readonly property var _groupInfo: ({
        recent: { label: "Recent passages", prefix: "searchRecent", icon: "file-text", scripture: true },
        bible: { label: "Bible", prefix: "searchBible", icon: "file-text", scripture: true },
        songs: { label: "Songs", prefix: "searchSong", icon: "music", scripture: false },
        verses: { label: "Verses", prefix: "searchVerse", icon: "file-text", scripture: true },
        media: { label: "Media", prefix: "searchMedia", icon: "image", scripture: false }
    })
    function groupOf(group: string): var {
        return _groupInfo[group]
    }
    // This doesn't bind to field.text directly. A new groups list on each keystroke would move
    // the highlight to the top.
    readonly property bool _nothingTyped: field.text === ""
    readonly property var groups: {
        if (_nothingTyped)
            return [{ group: "recent", list: PassageLookup.history }]
        const bible = { group: "bible", list: GlobalSearch.bible }
        const songs = { group: "songs", list: GlobalSearch.songs }
        const verses = { group: "verses", list: GlobalSearch.verses }
        const media = { group: "media", list: GlobalSearch.media }
        return _songTitled ? [songs, bible, verses, media] : [bible, songs, verses, media]
    }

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
    // Nothing highlighted in the recent passages, so a Return in the empty field adds nothing
    // to the service; Down picks the first.
    onRowsChanged: current = rows.length > 0 && !_nothingTyped ? 0 : -1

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
                                                        && keyOf(r) === keyOf(highlighted)) : -1
        const row = rows[again >= 0 ? again : current]
        if (row)
            openResult(row)
    }

    // "50 of 132" for a group the cap cut short, else empty.
    function countOf(group: string): string {
        const shown = groups.find(g => g.group === group).list.length
        const total = GlobalSearch.totals[group] ?? shown
        return total > shown ? shown + " of " + total : ""
    }

    // A reading or a verse: added to the service as a Scripture item.
    function isScripture(row: var): bool {
        return groupOf(row.group).scripture
    }

    // Names a result within its group: a reading has no id, only its reference, and a recent one its translation.
    function keyOf(row: var): string {
        return row.group === "recent" ? titleOf(row) : isScripture(row) ? row.data.reference : row.data.id
    }

    // What a reading or a verse is added or shown in. The Bible row follows the pick (#637).
    function translationOf(row: var): string {
        return row.group === "bible" ? GlobalSearch.passage.translation : row.data.translation
    }

    // The operator picked a translation, so the passage is what they want: Return adds it, even when a song with
    // the same title was highlighted.
    function highlightPassage() {
        current = rows.findIndex(r => r.group === "bible")
        list.positionViewAtIndex(current, ListView.Contain)
    }
    Shortcut {
        sequence: "Ctrl+T"
        enabled: panel.visible && panel.field.activeFocus && GlobalSearch.bible.length > 0
        onActivated: {
            GlobalSearch.passage.pickNext()
            panel.highlightPassage()
        }
    }

    // Opens a result without taking it live: a song in Edit; a reading or verse, which has nothing
    // else to open, goes into the service and closes the panel, so a second Return can't add
    // it twice. Media has no Open yet: #164 decides what a click on library media does.
    function openResult(row: var) {
        if (isScripture(row)) {
            if (ServiceList.openId !== "") {
                add(row)
                leaveRequested()
            }
            return
        }
        if (row.group !== "songs")
            return
        leaveRequested()
        songEditRequested(row.data.id)
    }

    // Show mode, then a song live from its first slide, the way a click on that slide in
    // Show takes a library song. A reading or verse goes live as a looked-up passage that
    // belongs to no service.
    function show(row: var) {
        const translation = isScripture(row) ? translationOf(row) : ""   // before closing ends the pick
        _lookupDone = true
        leaveRequested()
        showRequested()
        if (isScripture(row)) {
            PassageLookup.show(row.data.query, translation)
            return
        }
        SongLibrary.select(row.data.id)
        ServiceList.showLibrarySong()
        SongLibrary.goLive(0)
    }

    // Into the open service, after the selected item, as the sidebar adds them. The panel
    // stays up for the next one.
    function add(row: var) {
        _lookupDone = true
        if (row.group === "songs")
            ServiceList.addSong(row.data.id)
        else if (isScripture(row))
            ServiceList.addScripture(ServiceList.openId, row.data.query, -1, translationOf(row))
        else if (row.group === "media")
            ServiceList.addMedia(ServiceList.openId, row.data.id, row.data.title, -1)
    }

    // Something was added or shown since the panel opened, so closing it ends the pick (#637). Without that, the
    // operator may come back to the same lookup, so the pick stays.
    property bool _lookupDone: false

    // Open while the operator types in the field and it has something to search for, or while
    // it lists recent passages.
    readonly property bool _hasRows: !_nothingTyped || PassageLookup.history.length > 0
    function sync() {
        if (field.activeFocus && _hasRows)
            open()
        else
            close()
    }
    // A press outside closed it: the operator has moved on, so the field lets go of the keys.
    onClosed: {
        if (_lookupDone) {
            _lookupDone = false
            GlobalSearch.passage.startOver()
        }
        if (field.activeFocus && _hasRows)
            leaveRequested()
    }
    Connections {
        target: panel.field
        function onActiveFocusChanged() { panel.sync() }
        function onTextChanged() { panel.sync() }
    }

    function iconFor(row: var): string {
        return row.group === "media" && row.data.kind === "video" ? "video" : groupOf(row.group).icon
    }

    function titleOf(row: var): string {
        if (isScripture(row))
            return (row.group === "bible" ? "Add " : "") + row.data.reference + " (" + translationOf(row) + ")"
        return row.group === "media" ? row.data.name : row.data.title
    }

    // Why the passage can't show in the picked translation.
    function problemOf(row: var): string {
        return row.group === "bible" ? GlobalSearch.passage.problem : ""
    }

    function detailOf(row: var): string {
        if (problemOf(row) !== "")
            return problemOf(row)
        if (row.group === "recent")
            return ServiceList.openId !== "" ? "" : "Open a service to add it"
        if (row.group === "bible")
            return ServiceList.openId !== "" ? "A reading, after the selected item" : "Open a service to add it"
        if (row.group === "verses" && ServiceList.openId === "")
            return "Open a service to add it: " + row.data.snippet
        return row.group === "media" ? row.data.details : row.data.snippet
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
                text: panel.groupOf(header.section).label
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

            width: ListView.view.width
            implicitHeight: result.implicitHeight + (translations.active ? translations.height + Theme.xs * 2 : 0)

            // The translations for the passage (#637), under its title.
            Loader {
                id: translations
                active: row.modelData.group === "bible"
                anchors {
                    top: result.bottom
                    left: parent.left
                    right: parent.right
                    topMargin: Theme.xs
                    leftMargin: Theme.xs + 14 + Theme.sm   // the icon's place
                    rightMargin: Theme.xs
                }
                sourceComponent: TranslationChips {
                    passage: GlobalSearch.passage
                    onPicked: panel.highlightPassage()
                }
            }

            AbstractButton {
                id: result
                objectName: panel.groupOf(row.modelData.group).prefix + row.modelData.index
                anchors.top: parent.top
                anchors.left: parent.left
                anchors.right: parent.right
                implicitHeight: resultRow.implicitHeight + Theme.xs * 2
                focusPolicy: Qt.NoFocus
                hoverEnabled: true

                onClicked: panel.openResult(row.modelData)

                // The whole verse: the snippet shows one line of it.
                ToolTip.visible: hovered && !addButton.hovered && row.modelData.group === "verses"
                ToolTip.text: row.modelData.group === "verses" ? row.modelData.data.snippet : ""
                ToolTip.delay: 600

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
                            color: panel.problemOf(row.modelData) !== "" ? Theme.warning : Theme.textSecondary
                            wrapMode: panel.problemOf(row.modelData) !== "" ? Text.Wrap : Text.NoWrap
                            elide: Text.ElideRight
                        }
                    }

                    VIconButton {
                        id: addButton
                        objectName: "searchAdd"
                        enabled: ServiceList.openId !== ""
                        iconName: "plus"
                        iconSize: 14
                        implicitWidth: 22
                        implicitHeight: 22
                        focusPolicy: Qt.NoFocus
                        tooltipText: "Add to service"
                        onClicked: panel.add(row.modelData)
                    }

                    // This button goes live at once, so it is well away from Add (#582). A row without the
                    // button keeps the space for it, so every Add is in one column.
                    Item {
                        Layout.leftMargin: Theme.xl
                        Layout.rightMargin: Theme.xs
                        implicitWidth: showButton.implicitWidth
                        implicitHeight: showButton.implicitHeight

                        VButton {
                            id: showButton
                            objectName: "searchShow"
                            visible: row.modelData.group !== "media"
                            text: "Show live"
                            variant: "live"
                            compact: true
                            implicitHeight: 22
                            font: Theme.fontCaption
                            focusPolicy: Qt.NoFocus
                            onClicked: panel.show(row.modelData)
                        }
                    }
                }
            }
        }
    }
}
