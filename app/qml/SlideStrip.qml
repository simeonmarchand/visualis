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
    property string activeSlideText: ""
    // The active slide's content, for the text its added boxes show (#504).
    property var activeSlideContent: null
    property bool objectSelected: false

    signal beforeMutate()
    signal regionPicked(string regionId)
    signal regionCleared()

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
            enabled: strip.session.activeSlideKey !== ""
            onTriggered: {
                strip.beforeMutate()
                strip.session.duplicateSlide(strip.session.activeSlideKey)
            }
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

    VMenu {
        id: slideContextMenu
        objectName: "slideContextMenu"
        property string targetKey: ""
        property string targetGroupId: ""
        property int targetIndexInGroup: -1
        property bool targetEnabled: true
        minimumWidth: 170
        VMenuItem {
            text: "Insert Slide After"
            onTriggered: {
                strip.beforeMutate()
                strip.session.addSlide(slideContextMenu.targetGroupId, slideContextMenu.targetIndexInGroup)
            }
        }
        VMenuItem {
            text: "Duplicate Slide"
            onTriggered: {
                strip.beforeMutate()
                strip.session.duplicateSlide(slideContextMenu.targetKey)
            }
        }
        VMenuItem {
            objectName: "toggleSlideEnabledItem"
            text: slideContextMenu.targetEnabled ? "Disable Slide" : "Enable Slide"
            onTriggered: {
                strip.beforeMutate()
                strip.session.setSlideEnabled(!slideContextMenu.targetEnabled)
            }
        }
        VMenuSeparator {}
        VMenuItem {
            text: "Copy Style"
            onTriggered: strip.session.copySlideStyle(slideContextMenu.targetKey)
        }
        VMenuItem {
            text: "Paste Style"
            enabled: strip.session.hasCopiedStyle
            onTriggered: strip.session.pasteSlideStyle()
        }
        VMenuSeparator {}
        VMenuItem {
            text: "Delete Slide"
            onTriggered: {
                strip.beforeMutate()
                strip.session.removeSlide(slideContextMenu.targetKey)
            }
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
                        }

                        // Slide number + subtle background/notes metadata indicators below thumbnail.
                        RowLayout {
                            anchors.left: thumbBox.left
                            anchors.right: thumbBox.right
                            anchors.top: thumbBox.bottom
                            anchors.topMargin: 2
                            spacing: Theme.xs

                            Label {
                                Layout.fillWidth: true
                                text: (rowItem.slideIndex + 1) + "."
                                font.family: Theme.fontMonoCaption.family
                                font.pixelSize: Theme.fontMonoCaption.pixelSize
                                font.strikeout: rowItem.isDisabled
                                opacity: rowItem.isDisabled ? 0.55 : 1.0
                                color: rowItem.isSelected ? Theme.textPrimary : Theme.textSecondary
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

                        MouseArea {
                            anchors.fill: parent
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            cursorShape: Qt.PointingHandCursor
                            onClicked: mouse => {
                                strip.beforeMutate()
                                if (mouse.button === Qt.RightButton && strip.session.slidesEditable) {
                                    if (!rowItem.isSelected)
                                        strip.session.selectSlide(rowItem.slide.key, false)
                                    slideContextMenu.targetKey = rowItem.slide.key
                                    slideContextMenu.targetGroupId = rowItem.slide.groupId
                                    slideContextMenu.targetIndexInGroup = rowItem.slide.indexInGroup
                                    slideContextMenu.targetEnabled = !rowItem.isDisabled
                                    slideContextMenu.popup()
                                } else if (mouse.button === Qt.RightButton) {
                                    strip.session.selectSlide(rowItem.slide.key, false)   // nothing to edit: it's only picked
                                } else {
                                    const extend = (mouse.modifiers & (Qt.ControlModifier | Qt.MetaModifier | Qt.ShiftModifier)) !== 0
                                    strip.session.selectSlide(rowItem.slide.key, extend)
                                }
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

                    Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 26
                        color: Theme.bgPanel

                        TapHandler {
                            onTapped: strip.regionCleared()
                        }

                        Label {
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: Theme.sm + 2
                            text: "Objects"
                            font: Theme.fontSection
                            color: Theme.textSecondary
                        }

                        Rectangle {
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.bottom: parent.bottom
                            height: 1
                            color: Theme.borderSubtle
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
                        delegate: Rectangle {
                            id: objRow
                            required property var modelData
                            readonly property bool chosen: strip.objectSelected && strip.session.regionId === modelData.id
                            // The text the region shows on the active slide: the lyric in "main", and
                            // an added box's text; else the region's name.
                            readonly property string excerpt: {
                                const shown = modelData.id === "main" ? strip.activeSlideText
                                            : modelData.fixedText ? (strip.activeSlideContent?.regions[modelData.id]?.text ?? "")
                                            : ""
                                if (shown.trim() !== "")
                                    return shown.trim().replace(/\s+/g, " ")
                                return modelData.name !== "" ? modelData.name : modelData.id
                            }
                            objectName: "slideObject_" + modelData.id
                            width: objectsList.width
                            height: 30
                            color: chosen ? Theme.accent : (objHover.hovered ? Theme.bgSurfaceHover : "transparent")

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: Theme.sm + 2
                                anchors.rightMargin: Theme.sm
                                spacing: Theme.sm

                                VIcon {
                                    name: "type"
                                    size: 14
                                    color: objRow.chosen ? Theme.textOnAccent : Theme.textSecondary
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: objRow.excerpt
                                    font: Theme.fontBody
                                    color: objRow.chosen ? Theme.textOnAccent : Theme.textPrimary
                                    elide: Text.ElideRight
                                }
                            }

                            HoverHandler { id: objHover }
                            TapHandler {
                                onTapped: strip.regionPicked(objRow.modelData.id)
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
