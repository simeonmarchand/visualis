pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The slide editor's left rail (#177, #181): document title + '+' add slide, colored collapsible group-banded
// 16:9 slide thumbnails, and a pinned bottom Objects panel listing the active slide's regions.
Rectangle {
    id: strip
    objectName: "slideStrip"
    implicitWidth: 224
    color: Theme.bgWindow

    required property SlideSession session
    property real aspect: 16 / 9
    // The slide on the canvas, as a previewSlides entry, or null.
    property var activeSlide: null
    property bool objectSelected: false
    // The live slide's index in the session's previewSlides, or -1 (#578).
    property int liveRow: -1

    // What a group's heading can do to its group, as {rename, color, background, remove}. Each is a function that takes
    // the group's id. This is null for a document whose groups can't be changed.
    property var groupActions: null
    // Takes a box's id and returns its right-click menu.
    required property var boxMenuFor

    signal beforeMutate()
    signal regionPicked(string regionId)
    signal regionCleared()
    signal labelSettingsRequested()   // the list of slide labels in Settings
    signal slideEnabledRequested(bool enabled)   // for the selected slides

    // Collapsed section keys ("<occurrenceIndex>:<groupId>") for the current document.
    property var collapsedSections: ({})
    // Set once, not bound: a binding would follow `changed` before onChanged could compare.
    property string _trackedDocumentId
    Component.onCompleted: _trackedDocumentId = session.documentId

    Connections {
        target: strip.session
        function onChanged() {
            if (strip.session.documentId !== strip._trackedDocumentId) {
                strip._trackedDocumentId = strip.session.documentId
                strip.collapsedSections = ({})
            }
        }
    }

    // Used by the menu's Delete Slide and by the Delete key (#557). It asks first only when the
    // deletion would change what's on air.
    function deleteSlide(slideKey: string) {
        const slideText = strip.textOf(slideKey)
        deleteLiveDialog.run("Delete this slide?", "Delete",
                             air => air.removing(strip.session.documentId, slideKey),
                             () => {
                                 // A restore from Settings can put a different slide under the same key
                                 // while the question is open.
                                 if (strip.textOf(slideKey) === slideText)
                                     strip.removeSlide(slideKey)
                             })
    }

    function textOf(slideKey: string): string {
        return strip.session.previewSlides.find(s => s.key === slideKey)?.text ?? ""
    }

    function removeSlide(slideKey: string) {
        strip.beforeMutate()
        strip.session.removeSlide(slideKey)
    }

    // The section of the tile that was picked last. Each section of a repeated group lists the group's slides.
    property string pickedSection: ""

    // Runs the Edit menu's "cut", "copy", "paste" or "duplicate" on a slide (#558). A key gives no
    // warning, so it never changes what's on air. The slide's menu can.
    function run(command: string, slideKey: string) {
        strip.beforeMutate()
        const air = AirGuard.onAir, document = strip.session.documentId
        if (command === "cut" ? air.removing(document, slideKey)
                              : command !== "copy" && air.insertingAfter(document, slideKey))
            return
        if (command === "cut")
            strip.session.cutSlide(slideKey)
        else if (command === "copy")
            strip.session.copySlide(slideKey)
        else if (command === "paste")
            strip.pickNew(strip.session.pasteSlide(slideKey))
        else if (command === "duplicate")
            strip.duplicateSlide(slideKey)
    }

    function duplicateSlide(slideKey: string) {
        strip.beforeMutate()
        strip.pickNew(strip.session.duplicateSlide(slideKey))
    }

    // Picks the new slide, which the session has selected, and scrolls to it. A repeated Paste or
    // Duplicate then goes after it. The key is "" if the session refused the slide.
    function pickNew(slideKey: string) {
        if (slideKey === "")
            return
        DeleteKey.pickKey(SlidePicks.inEdit(slideKey), strip)
        const inSection = strip.slideRows.findIndex(r => r.slide.key === slideKey && r.sectionKey === strip.pickedSection)
        slideList.positionViewAtIndex(inSection >= 0 ? inSection : strip.slideRows.findIndex(r => r.slide.key === slideKey),
                                      ListView.Contain)
    }

    AirEditDialog {
        id: deleteLiveDialog
        objectName: "deleteLiveSlideDialog"
        iconName: "trash"
        iconColor: Theme.danger
        acceptIcon: "trash"
    }

    function isSectionCollapsed(sectionKey: string): bool {
        return !!collapsedSections[sectionKey]
    }

    function toggleSection(sectionKey: string) {
        const next = Object.assign({}, collapsedSections)
        next[sectionKey] = !next[sectionKey]
        collapsedSections = next
    }

    // Builds flat display entries from previewSlides so each contiguous run of a group gets
    // one collapsible colored header band (including repeated groups in an arrangement).
    // Collapse state is read inside each delegate so toggling a section never rebuilds the model.
    readonly property var slideRows: {
        const slides = strip.session.previewSlides
        const out = []
        let lastGroup = ""
        let sectionIndex = -1
        for (let i = 0; i < slides.length; ++i) {
            const s = slides[i]
            const isFirstInSection = i === 0 || s.groupId !== lastGroup
            if (isFirstInSection) {
                sectionIndex += 1
                lastGroup = s.groupId
            }
            const sectionKey = sectionIndex + ":" + s.groupId
            out.push({
                slideIndex: i,
                slide: s,
                showHeader: isFirstInSection,
                sectionKey: sectionKey
            })
        }
        return out
    }

    // Group labels offered under the '+' menu's Add Group; the adapter's (EditView: song sections).
    property var groupPresets: []

    VMenu {
        id: addMenu
        objectName: "slideStripAddMenu"
        minimumWidth: 180
        VMenuItem {
            objectName: "addSlideMenuItem"
            text: "Add Slide"
            onTriggered: {
                strip.beforeMutate()
                strip.session.addSlide()
            }
        }
        VMenuItem {
            text: "Duplicate Selected Slide"
            shortcutText: "\u2318D"
            enabled: strip.session.activeSlideKey !== ""
            onTriggered: strip.duplicateSlide(strip.session.activeSlideKey)
        }
        VMenuSeparator {}
        VMenu {
            objectName: "slideStripAddGroupMenu"
            title: "Add Group"
            enabled: strip.groupPresets.length > 0
            minimumWidth: 160
            Repeater {
                model: strip.groupPresets
                delegate: VMenuItem {
                    required property string modelData
                    objectName: "addGroup_" + modelData
                    text: modelData
                    onTriggered: {
                        strip.beforeMutate()
                        strip.session.addGroup(modelData)
                    }
                }
            }
        }
    }

    // The right-click menu of a group's heading (#571).
    VMenu {
        id: groupMenu
        objectName: "stripGroupMenu"
        property string groupId: ""
        property string sectionKey: ""
        component GroupItem: VMenuItem {
            offered: strip.groupActions !== null
        }
        function run(action: var) {
            strip.beforeMutate()
            action(groupMenu.groupId)
        }

        VMenuItem {
            objectName: "addSlideToGroupItem"
            text: "Add Slide"
            offered: strip.session.slidesEditable
            onTriggered: {
                strip.beforeMutate()
                strip.session.addSlide(groupMenu.groupId)
            }
        }
        GroupItem {
            objectName: "renameGroupItem"
            text: "Rename…"
            onTriggered: groupMenu.run(strip.groupActions.rename)
        }
        VMenuSeparator {}
        GroupItem {
            objectName: "colorGroupItem"
            text: "Color…"
            onTriggered: groupMenu.run(strip.groupActions.color)
        }
        GroupItem {
            objectName: "backgroundGroupItem"
            text: "Background…"
            onTriggered: groupMenu.run(strip.groupActions.background)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "foldGroupItem"
            text: strip.isSectionCollapsed(groupMenu.sectionKey) ? "Expand" : "Collapse"
            onTriggered: strip.toggleSection(groupMenu.sectionKey)
        }
        VMenuSeparator {}
        GroupItem {
            objectName: "removeGroupItem"
            text: "Remove Group"
            onTriggered: groupMenu.run(strip.groupActions.remove)
        }
    }

    VMenu {
        id: slideContextMenu
        objectName: "slideContextMenu"
        property var target: ({})   // the right-clicked slide, as slideRows has it
        property string targetSection: ""
        // The slide is one of those selected, and the menu is for all of them. Otherwise it's for the slide alone, and the
        // selection stays until an item that works on it is chosen (#570).
        property bool onSelection: false
        readonly property string targetKey: target.key ?? ""
        readonly property bool oneSlide: !onSelection || strip.session.selectedKeys.length < 2
        // Whether the keys act on this slide, so the menu can show them.
        readonly property bool keysActHere: DeleteKey.picked === SlidePicks.inEdit(targetKey)

        // For an item that works on the session's selected slides. If the slide is gone by now, another one stays
        // selected, and the item does nothing.
        function onSelected(action: var) {
            if (!onSelection) {
                strip.session.selectSlide(targetKey, false)
                if (!strip.session.selectedKeys.includes(targetKey))
                    return
            }
            action()
        }
        minimumWidth: 170
        VMenuItem {
            objectName: "insertSlideItem"
            text: "Insert Slide After"
            enabled: slideContextMenu.oneSlide
            onTriggered: {
                strip.beforeMutate()
                strip.session.addSlide(slideContextMenu.target.groupId, slideContextMenu.target.indexInGroup)
            }
        }
        VMenuItem {
            objectName: "duplicateSlideItem"
            text: "Duplicate Slide"
            shortcutText: slideContextMenu.keysActHere ? "\u2318D" : ""
            enabled: slideContextMenu.oneSlide
            onTriggered: {
                strip.pickedSection = slideContextMenu.targetSection
                strip.duplicateSlide(slideContextMenu.targetKey)
            }
        }
        VMenuItem {
            objectName: "toggleSlideEnabledItem"
            readonly property bool enables: slideContextMenu.target.enabled === false
            text: enables ? "Enable Slide" : "Disable Slide"
            onTriggered: slideContextMenu.onSelected(() => strip.slideEnabledRequested(enables))
        }
        SlideLabelMenu {
            objectName: "slideStripLabelMenu"
            settings: slideContextMenu.onSelection ? strip.session.slideSettings : { label: slideContextMenu.target.label }
            onChose: slideLabel => {
                strip.beforeMutate()
                slideContextMenu.onSelected(() => strip.session.changeSlides({ label: slideLabel }))
            }
            onEditLabelsRequested: strip.labelSettingsRequested()
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "copySlideStyleItem"
            text: "Copy Text Style"
            enabled: slideContextMenu.oneSlide
            onTriggered: strip.session.copySlideStyle(slideContextMenu.targetKey)
        }
        VMenuItem {
            objectName: "pasteSlideStyleItem"
            text: "Paste Text Style"
            enabled: strip.session.hasCopiedStyle
            onTriggered: slideContextMenu.onSelected(() => strip.session.pasteSlideStyle())
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "deleteSlideItem"
            text: "Delete Slide"
            shortcutText: slideContextMenu.keysActHere ? "\u232B" : ""
            enabled: slideContextMenu.oneSlide
            onTriggered: strip.deleteSlide(slideContextMenu.targetKey)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Top header: document title + '+' quick add slide + menu
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 36
            color: Theme.bgWindow

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.sm + 2
                anchors.rightMargin: Theme.xs
                spacing: Theme.xs

                Label {
                    Layout.fillWidth: true
                    text: strip.session.title !== "" ? strip.session.title : "Untitled"
                    font: Theme.fontBodyMedium
                    color: Theme.textPrimary
                    elide: Text.ElideRight
                }

                VIconButton {
                    id: addSlideButton
                    objectName: "addSlideButton"
                    visible: strip.session.slidesEditable
                    iconName: "plus"
                    compact: true
                    tooltipText: "Add slide"
                    onClicked: {
                        strip.beforeMutate()
                        strip.session.addSlide()
                    }
                }

                VIconButton {
                    id: slideStripMenuButton
                    objectName: "slideStripMenuButton"
                    visible: strip.session.slidesEditable
                    iconName: "more-horizontal"
                    compact: true
                    tooltipText: "Slide & group actions"
                    onClicked: addMenu.popup(slideStripMenuButton, 0, slideStripMenuButton.height)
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

        // Resizable vertical split: grouped slide thumbnails above, Objects panel pinned below.
        SplitView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            orientation: Qt.Vertical

            handle: VSplitHandle {
                splitOrientation: Qt.Vertical
            }

            ListView {
                id: slideList
                objectName: "editSlideList"
                implicitHeight: 400
                SplitView.fillHeight: true
                SplitView.minimumHeight: 160
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                spacing: 0
                model: strip.slideRows
                ScrollBar.vertical: VScrollBar {}

                MenuTarget {
                    parent: slideList
                    anchors.fill: parent
                    z: -1
                    enabled: strip.session.slidesEditable
                    key: "space:strip"
                    menuFor: () => addMenu
                    markRadius: 0
                }

                delegate: Column {
                    id: rowItem
                    required property var modelData
                    readonly property var slide: modelData.slide
                    readonly property int slideIndex: modelData.slideIndex
                    readonly property bool collapsed: strip.isSectionCollapsed(modelData.sectionKey)
                    readonly property color groupTint: Theme.groupFill(slide.groupColor)
                    readonly property bool isSelected: strip.session.selectedKeys.includes(slide.key)
                    readonly property bool isActive: strip.session.activeSlideKey === slide.key
                    readonly property bool isDisabled: slide.enabled === false
                    width: slideList.width

                    // Colored collapsible group header band.
                    Rectangle {
                        objectName: "slideGroupHeader_" + rowItem.slideIndex
                        visible: rowItem.modelData.showHeader
                        width: parent.width
                        height: 24
                        color: Qt.rgba(rowItem.groupTint.r, rowItem.groupTint.g, rowItem.groupTint.b, 0.34)

                        Rectangle {
                            anchors.left: parent.left
                            anchors.top: parent.top
                            anchors.bottom: parent.bottom
                            width: 3
                            color: rowItem.groupTint
                        }

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: Theme.sm
                            anchors.rightMargin: Theme.sm
                            spacing: Theme.xs

                            VIcon {
                                name: rowItem.collapsed ? "chevron-right" : "chevron-down"
                                size: 12
                                color: Theme.textPrimary
                            }

                            Label {
                                Layout.fillWidth: true
                                text: rowItem.slide.groupLabel !== "" ? rowItem.slide.groupLabel : "Slides"
                                font: Theme.fontCaption
                                color: Theme.textPrimary
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: strip.toggleSection(rowItem.modelData.sectionKey)
                        }
                        MenuTarget {
                            anchors.fill: parent
                            key: "stripGroup:" + rowItem.modelData.sectionKey
                            menuFor: () => {
                                groupMenu.groupId = rowItem.slide.groupId
                                groupMenu.sectionKey = rowItem.modelData.sectionKey
                                return groupMenu
                            }
                            markRadius: 0
                        }
                    }

                    // 16:9 thumbnail card tinted subtly by the group color.
                    Rectangle {
                        id: tileCard
                        objectName: "previewTile" + rowItem.slideIndex
                        visible: !rowItem.collapsed
                        width: parent.width
                        height: visible ? thumbBox.height + 24 : 0
                        color: Qt.rgba(rowItem.groupTint.r, rowItem.groupTint.g, rowItem.groupTint.b,
                                       rowItem.isSelected ? 0.24 : 0.12)

                        // 16:9 preview box
                        Rectangle {
                            id: thumbBox
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.top: parent.top
                            anchors.leftMargin: Theme.sm
                            anchors.rightMargin: Theme.sm
                            anchors.topMargin: Theme.xs + 2
                            height: Math.max(48, Math.round(width / strip.aspect))
                            color: Theme.canvasBlack
                            radius: 3
                            clip: true
                            opacity: rowItem.isDisabled ? Theme.disabledOpacity : 1.0

                            AudienceLyrics {
                                anchors.fill: parent
                                content: rowItem.slide.content
                                outputAspect: strip.aspect
                                showsLive: false
                            }

                            Label {
                                anchors.centerIn: parent
                                visible: rowItem.slide.text.trim() === ""
                                         && rowItem.slide.content.image.toString() === ""
                                text: "Blank"
                                font: Theme.fontCaption
                                color: Theme.textTertiary
                            }

                            // Disabled badge (#180)
                            Rectangle {
                                objectName: "disabledBadge"
                                visible: rowItem.isDisabled
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.margins: 4
                                width: disabledBadgeText.implicitWidth + 8
                                height: disabledBadgeText.implicitHeight + 2
                                radius: Theme.radiusSm
                                color: Theme.scrim

                                Label {
                                    id: disabledBadgeText
                                    anchors.centerIn: parent
                                    text: "Disabled"
                                    font: Theme.fontCaption
                                    color: Theme.textPrimary
                                }
                            }

                            // Selection / active ring
                            Rectangle {
                                anchors.fill: parent
                                color: "transparent"
                                radius: 3
                                border.width: rowItem.isSelected ? 2 : 1
                                border.color: rowItem.isSelected || rowItem.isActive ? Theme.accent : Theme.borderDefault
                            }

                            // Per-slide override marker (kept for tst_songeditor contract)
                            Rectangle {
                                objectName: "overrideMarker"
                                visible: rowItem.slide.overrides > 0
                                anchors.right: parent.right
                                anchors.top: parent.top
                                anchors.margins: 4
                                width: 8
                                height: 8
                                radius: Theme.radiusPill
                                color: Theme.warning
                            }

                            CutTextBadge {
                                objectName: "cutTextBadge"
                                anchors.right: parent.right
                                anchors.bottom: parent.bottom
                                anchors.margins: 4
                                content: rowItem.slide.content
                            }
                        }

                        // Below the thumbnail: the slide number, the live mark (#578), the slide label (#405), and the
                        // background and notes indicators.
                        RowLayout {
                            anchors.left: thumbBox.left
                            anchors.right: thumbBox.right
                            anchors.top: thumbBox.bottom
                            anchors.topMargin: 2
                            spacing: Theme.xs

                            Label {
                                Layout.fillWidth: true
                                Layout.minimumWidth: implicitWidth
                                text: (rowItem.slideIndex + 1) + "."
                                font.family: Theme.fontMonoCaption.family
                                font.pixelSize: Theme.fontMonoCaption.pixelSize
                                font.strikeout: rowItem.isDisabled
                                opacity: rowItem.isDisabled ? 0.55 : 1.0
                                color: rowItem.isSelected ? Theme.textPrimary : Theme.textSecondary
                            }

                            LiveBadge {
                                objectName: "stripLive"
                                visible: rowItem.slideIndex === strip.liveRow
                                Layout.preferredHeight: 15   // as the label's, so the row stays as tall
                            }

                            SlideLabelChip {
                                objectName: "stripSlideLabel"
                                slideLabel: rowItem.slide.label ?? ({})
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.maximumWidth: implicitWidth
                                Layout.preferredHeight: 15   // the space below the thumbnail
                            }

                            VIcon {
                                objectName: "backgroundMarker"
                                visible: !!rowItem.slide.hasBackground
                                name: "image"
                                size: 11
                                color: Theme.accent
                            }

                            VIcon {
                                objectName: "notesMarker"
                                visible: !!rowItem.slide.hasNotes
                                name: "file-text"
                                size: 11
                                color: Theme.textSecondary
                            }
                        }

                        DeleteTarget {
                            id: deleteTarget
                            anchors.fill: parent
                            key: SlidePicks.inEdit(rowItem.slide.key)
                            enabled: strip.session.slidesEditable && rowItem.isSelected
                            onRequested: strip.deleteSlide(rowItem.slide.key)
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: mouse => {
                                strip.beforeMutate()
                                strip.pickedSection = rowItem.modelData.sectionKey
                                const extend = (mouse.modifiers & (Qt.ControlModifier | Qt.MetaModifier | Qt.ShiftModifier)) !== 0
                                strip.session.selectSlide(rowItem.slide.key, extend)
                                DeleteKey.pick(deleteTarget)
                            }
                        }
                        MenuTarget {
                            anchors.fill: parent
                            key: SlidePicks.inEdit(rowItem.slide.key)
                            alsoMarked: slideContextMenu.visible && slideContextMenu.onSelection && rowItem.isSelected
                            menuFor: () => {
                                strip.beforeMutate()
                                if (!strip.session.slidesEditable)
                                    return null
                                slideContextMenu.target = rowItem.slide
                                slideContextMenu.targetSection = rowItem.modelData.sectionKey
                                slideContextMenu.onSelection = rowItem.isSelected
                                if (rowItem.isSelected && slideContextMenu.oneSlide) {
                                    strip.pickedSection = rowItem.modelData.sectionKey
                                    DeleteKey.pick(deleteTarget)
                                }
                                return slideContextMenu
                            }
                        }
                    }
                }
            }

            // Pinned bottom Objects panel listing the active slide's template regions.
            Rectangle {
                id: objectsPanel
                objectName: "slideObjects"
                implicitHeight: 112
                SplitView.preferredHeight: 112
                SplitView.minimumHeight: 72
                SplitView.maximumHeight: 240
                color: Theme.bgWindow

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 0

                    VObjectsHeader {
                        Layout.fillWidth: true

                        TapHandler {
                            onTapped: strip.regionCleared()
                        }
                    }

                    ListView {
                        id: objectsList
                        objectName: "slideObjectsList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        model: strip.session.regions

                        TapHandler {
                            onTapped: eventPoint => {
                                if (objectsList.indexAt(eventPoint.position.x, eventPoint.position.y + objectsList.contentY) < 0)
                                    strip.regionCleared()
                            }
                        }
                        delegate: VObjectRow {
                            id: objRow
                            required property var modelData
                            chosen: strip.objectSelected && strip.session.regionId === modelData.id
                            // The text the region shows on the active slide: the lyric for "main",
                            // an added box's text, and the region's name otherwise.
                            readonly property string excerpt: {
                                const shown = modelData.id === "main" ? (strip.activeSlide?.text ?? "")
                                            : modelData.takesSlideText ? (strip.activeSlide?.content?.regions[modelData.id]?.text ?? "")
                                            : ""
                                if (shown.trim() !== "")
                                    return shown.trim().replace(/\s+/g, " ")
                                return modelData.name !== "" ? modelData.name : modelData.id
                            }
                            objectName: "slideObject_" + modelData.id
                            width: objectsList.width
                            text: excerpt

                            TapHandler {
                                onTapped: strip.regionPicked(objRow.modelData.id)
                            }
                            MenuTarget {
                                anchors.fill: parent
                                enabled: strip.session.slidesEditable && strip.activeSlide !== null
                                key: "box:" + objRow.modelData.id
                                menuFor: () => strip.boxMenuFor(objRow.modelData.id)
                                markRadius: 0
                            }
                        }
                    }
                }
            }
        }
    }

    // Right hairline border
    Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: 1
        color: Theme.borderSubtle
    }
}
