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
    closePolicy: resultMenu.visible ? Popup.NoAutoClose : Popup.CloseOnPressOutsideParent   // the menu is outside it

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
    function headerOf(group: string): string {
        const label = groupOf(group).label
        return group === "verses" && GlobalSearch.versesInstead !== ""
            ? label + " in " + GlobalSearch.versesInstead + ". " + BibleLibrary.defaultTranslation + " can't be searched."
            : label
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
    // A picked translation means the passage is wanted, so results that come in later leave it highlighted.
    onRowsChanged: current = rows.length === 0 || _nothingTyped ? -1 : _picked ? Math.max(0, _passageRow()) : 0
    readonly property bool _picked: GlobalSearch.passage.translation !== GlobalSearch.passage.translations[0].abbrev
    function _passageRow(): int { return rows.findIndex(r => r.group === "bible") }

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

    // Identifies a result within its group. A reading has no id, so its reference identifies it. A recent reading
    // also needs its translation.
    function keyOf(row: var): string {
        if (row.group === "recent")
            return row.data.reference + "|" + row.data.translation
        return isScripture(row) ? row.data.reference : row.data.id
    }

    // The translation that a reading or a verse is added or shown in. The Bible row uses the picked one (#637).
    function translationOf(row: var): string {
        return row.group === "bible" ? GlobalSearch.passage.translation : row.data.translation
    }

    // Cmd+T picks the next translation for what's typed now, without waiting for the typing pause, and highlights the
    // passage, so Return adds it even when a song with the same title was highlighted.
    Shortcut {
        sequence: "Ctrl+T"
        enabled: panel.field.activeFocus && !panel._nothingTyped
        onActivated: {
            GlobalSearch.searchNow()
            if (GlobalSearch.bible.length === 0)
                return
            GlobalSearch.passage.pickNext()
            panel.current = panel._passageRow()
            Qt.callLater(() => list.positionViewAtIndex(panel.current, ListView.Contain))   // once its message is laid out
        }
    }

    // Says whether the passage is still loading from API.Bible (#208). It can't go live until it has loaded.
    function isGetting(row: var): bool {
        return row.group === "bible" && GlobalSearch.passage.getting
    }

    // This is the right-click menu of a result (#641). The panel stays open behind the menu, and the field keeps its
    // text. The field gets the focus back when the menu closes.
    ServiceMenu {
        id: resultMenu
        objectName: "searchResultMenu"
        property var row: null   // the result, as in `rows`. A new search can replace the list while the menu is open.
        readonly property bool isSong: row?.group === "songs"

        // This moves the focus out of the field, so it waits until the closing menu has given the focus back.
        function leaveWith(action: var) {
            const chosen = row
            Qt.callLater(() => action(chosen))
        }

        VMenuItem {
            objectName: "searchMenuAdd"
            text: resultMenu.addToServiceText
            enabled: resultMenu.serviceId !== ""
            onTriggered: panel.add(resultMenu.row)
        }
        VMenuItem {
            objectName: "searchMenuEdit"
            text: "Edit…"
            offered: resultMenu.isSong
            onTriggered: resultMenu.leaveWith(panel.openResult)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "searchMenuShow"
            readonly property bool getting: resultMenu.row !== null && panel.isGetting(resultMenu.row)
            text: "Show live"
            offered: resultMenu.row !== null && resultMenu.row.group !== "media"
            enabled: !getting   // as the row's button
            toolTip: getting ? GlobalSearch.passage.progress : ""
            onTriggered: resultMenu.leaveWith(panel.show)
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
        if (row.group === "bible")
            GlobalSearch.passage.setUsed(false)   // closing the panel keeps the pick: this may be refused
        leaveRequested()
        showRequested()
        if (isScripture(row)) {
            const shown = PassageLookup.show(row.data.query, translationOf(row))
            if (row.group === "bible") {
                GlobalSearch.passage.setUsed(shown)
                GlobalSearch.passage.closed()
            }
            return
        }
        SongLibrary.select(row.data.id)
        ServiceList.showLibrarySong()
        SongLibrary.goLive(0)
    }

    // Into the open service, after the selected item, as the sidebar adds them. The panel
    // stays up for the next one.
    function add(row: var) {
        if (row.group === "songs")
            ServiceList.addSong(row.data.id)
        else if (isScripture(row)) {
            const added = ServiceList.addScripture(ServiceList.openId, row.data.query, -1, translationOf(row))
            if (row.group === "bible")
                GlobalSearch.passage.setUsed(added)
        } else if (row.group === "media")
            ServiceList.addMedia(ServiceList.openId, row.data.id, row.data.title, -1)
    }

    // Open while the operator types in the field and it has something to search for, or while
    // it lists recent passages.
    readonly property bool _hasRows: !_nothingTyped || PassageLookup.history.length > 0
    function sync() {
        if ((field.FieldFocus.active || resultMenu.visible) && _hasRows)
            open()
        else
            close()
    }
    // A press outside closed it: the operator has moved on, so the field lets go of the keys.
    onClosed: {
        GlobalSearch.passage.closed()
        if (field.activeFocus && _hasRows)
            leaveRequested()
    }
    Connections {
        target: panel.field.FieldFocus
        function onActiveChanged() { panel.sync() }
    }
    Connections {
        target: panel.field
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

    function detailOf(row: var): string {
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
                text: panel.headerOf(header.section)
                elide: Text.ElideRight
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
            readonly property bool isPassage: modelData.group === "bible"
            readonly property bool getting: panel.isGetting(modelData)
            // Why the passage can't show in the picked translation (#637).
            // A recent one is asked about again whenever the translations change, and only while the panel shows.
            readonly property string problem: {
                if (isPassage)
                    return GlobalSearch.passage.problem
                return modelData.group === "recent" && panel.visible && BibleLibrary.translations.length > 0
                    ? BibleLibrary.whyNotShown(modelData.data.translation, modelData.data.query) : ""
            }

            width: ListView.view.width
            implicitHeight: result.implicitHeight + (notes.visible ? notes.implicitHeight : 0)

            // Under the title: the translations for the passage (#637), then the problem. The problem is last, so a
            // pick that brings one up doesn't move the chips under the pointer.
            Column {
                id: notes
                visible: row.isPassage || row.problem !== ""
                anchors {
                    top: result.bottom
                    left: parent.left
                    right: parent.right
                    leftMargin: Theme.xs + 14 + Theme.sm   // the icon's place
                    rightMargin: Theme.xs
                }
                topPadding: row.isPassage ? Theme.xs : 0
                bottomPadding: Theme.xs
                spacing: Theme.xs

                Loader {
                    active: row.isPassage
                    visible: active
                    width: parent.width
                    sourceComponent: TranslationChips {
                        passage: GlobalSearch.passage
                        onPicked: panel.current = row.index
                    }
                }
                Text {
                    objectName: "searchPassageState"
                    visible: text !== ""
                    width: parent.width
                    text: row.getting ? GlobalSearch.passage.progress : row.problem
                    textFormat: Text.PlainText
                    font: Theme.fontCaption
                    color: row.getting ? Theme.textSecondary : Theme.warning
                    wrapMode: Text.Wrap
                }
                VButton {
                    objectName: "searchInstead"
                    visible: row.isPassage && GlobalSearch.passage.instead !== ""
                    text: "Use " + GlobalSearch.passage.instead
                    variant: "secondary"
                    compact: true
                    implicitHeight: 22
                    font: Theme.fontCaption
                    focusPolicy: Qt.NoFocus
                    onClicked: {
                        GlobalSearch.passage.pick(GlobalSearch.passage.instead)
                        panel.current = row.index
                    }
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
                            color: Theme.textSecondary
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
                            enabled: !row.getting   // it shows what the row says, once that is here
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

            MenuTarget {
                anchors.fill: parent
                key: "result:" + row.modelData.group + ":" + panel.keyOf(row.modelData)
                menuFor: () => {
                    resultMenu.row = row.modelData
                    return resultMenu
                }
            }
        }
    }
}
