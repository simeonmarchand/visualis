pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Visualis.Ui

// The library's images and videos (#97): a thumbnail grid with search, import, and delete.
// Drag a tile into the service, or right-click it to add it there (#99).
ColumnLayout {
    id: pane
    spacing: Theme.sm

    readonly property bool dialogOpen: deleteDialog.visible || reportDialog.visible

    component DarkMenuItem: MenuItem {
        id: menuItem
        implicitWidth: 190
        implicitHeight: 28
        leftPadding: Theme.sm + 2
        rightPadding: Theme.sm + 2
        topPadding: 0
        bottomPadding: 0
        font: Theme.fontBody
        opacity: enabled ? 1.0 : 0.45

        contentItem: Text {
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

    Item {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.topMargin: Theme.sm
        implicitHeight: searchField.implicitHeight

        VSearchField {
            id: searchField
            objectName: "mediaSearch"
            anchors.fill: parent
            placeholderText: "Search media"
            text: MediaLibrary.search
            onTextEdited: MediaLibrary.search = text
            onCleared: MediaLibrary.search = ""
        }
    }

    GridView {
        id: grid
        objectName: "mediaGrid"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: Theme.xs
        Layout.rightMargin: Theme.xs
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cellWidth: Math.max(80, Math.floor(width / 2))
        cellHeight: Math.round((cellWidth - Theme.sm) * 9 / 16) + 30
        model: MediaLibrary.assets
        ScrollBar.vertical: VScrollBar {}

        delegate: Item {
            id: tile
            required property var modelData
            required property int index
            objectName: "mediaTile" + index
            width: grid.cellWidth
            height: grid.cellHeight

            Rectangle {
                id: card
                anchors.fill: parent
                anchors.margins: Theme.xs
                radius: Theme.radiusSm
                color: hover.hovered ? Theme.bgSurfaceHover : Theme.bgSurface
                border.width: 1
                border.color: hover.hovered ? Theme.borderStrong : Theme.borderSubtle
                clip: true

                Behavior on border.color {
                    ColorAnimation {
                        duration: Theme.durationFast
                        easing.type: Theme.easingType
                    }
                }

                Rectangle {
                    id: frame
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    height: Math.round(width * 9 / 16)
                    color: Theme.canvasBlack

                    Image {
                        anchors.fill: parent
                        source: tile.modelData.thumbnail
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true   // decoding a thumbnail never holds up the window
                        sourceSize.width: 320
                    }

                    Rectangle {
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: Theme.xs
                        visible: tile.modelData.kind === "video"
                        width: 20
                        height: 16
                        radius: Theme.radiusSm
                        color: Theme.scrim
                        border.width: 1
                        border.color: Theme.borderDefault

                        VIcon {
                            anchors.centerIn: parent
                            name: "video"
                            size: 10
                            color: Theme.textPrimary
                        }
                    }
                }

                Label {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: frame.bottom
                    anchors.bottom: parent.bottom
                    anchors.leftMargin: Theme.xs + 2
                    anchors.rightMargin: Theme.xs + 2
                    verticalAlignment: Text.AlignVCenter
                    text: tile.modelData.name
                    elide: Text.ElideMiddle
                    font: Theme.fontCaption
                    color: hover.hovered ? Theme.textPrimary : Theme.textSecondary
                }
            }

            MediaDrag {
                id: dragged
                assetId: tile.modelData.id
                mediaTitle: pane.titleOf(tile.modelData.name)
                thumbnail: tile.modelData.thumbnail
                kind: tile.modelData.kind
                width: frame.width
                height: frame.height
                Drag.active: dragArea.drag.active
                // Above the panes while it moves, so the grid's clip doesn't hide it.
                states: State {
                    when: dragArea.drag.active
                    ParentChange { target: dragged; parent: tile.Window.contentItem }
                }
            }

            MouseArea {
                id: dragArea
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                drag.target: dragged
                // Dropped where the pointer is: not the thumbnail's middle, and not trailing it by
                // the drag threshold.
                drag.smoothed: false
                onPressed: mouse => {
                    pane.forceActiveFocus()
                    dragged.Drag.hotSpot = Qt.point(mouse.x, mouse.y)
                }
                onReleased: {
                    if (drag.active)
                        dragged.Drag.drop()
                    dragged.x = 0
                    dragged.y = 0
                }
                onClicked: mouse => {
                    if (mouse.button !== Qt.RightButton)
                        return
                    tileMenu.assetId = tile.modelData.id
                    tileMenu.mediaTitle = dragged.mediaTitle
                    deleteDialog.assetId = tile.modelData.id
                    deleteDialog.assetName = tile.modelData.name
                    tileMenu.popup()
                }
            }

            VTooltip {
                visible: hover.hovered && tile.modelData.details !== ""
                text: tile.modelData.details
            }
            HoverHandler { id: hover }
        }

        ColumnLayout {
            anchors.centerIn: parent
            width: Math.max(0, parent.width - Theme.xl)
            visible: grid.count === 0
            spacing: Theme.xs + 2

            VIcon {
                Layout.alignment: Qt.AlignHCenter
                name: MediaLibrary.search !== "" ? "search" : "image"
                size: 22
                color: Theme.textTertiary
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font: Theme.fontCaption
                color: Theme.textSecondary
                text: MediaLibrary.search !== "" ? "No media matches." : "No media yet. Import images or videos."
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: reportBox.visible ? 0 : Theme.sm
        spacing: Theme.xs + 2

        VButton {
            id: importButton
            Layout.fillWidth: true
            text: "Import…"
            iconName: "plus"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            enabled: SongLibrary.error === "" && !MediaLibrary.importing
            onClicked: importMenu.popup(importButton, 0, importButton.height + 2)
        }
        VButton {
            text: "Stop"
            iconName: "x"
            variant: "danger"
            compact: true
            focusPolicy: Qt.NoFocus
            visible: MediaLibrary.importing
            onClicked: MediaLibrary.stopImport()
        }
    }

    ColumnLayout {
        id: reportBox
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: Theme.sm
        spacing: Theme.xs
        visible: reportLabel.text !== ""

        Label {
            id: reportLabel
            objectName: "mediaReport"
            Layout.fillWidth: true
            visible: text !== ""
            text: MediaLibrary.importing ? MediaLibrary.importProgress : MediaLibrary.reportSummary
            wrapMode: Text.WordWrap
            maximumLineCount: 10
            elide: Text.ElideRight
            font: Theme.fontCaption
            color: Theme.textSecondary
        }

        VButton {
            text: "Details…"
            variant: "ghost"
            compact: true
            focusPolicy: Qt.NoFocus
            visible: !MediaLibrary.importing && MediaLibrary.report !== MediaLibrary.reportSummary
            onClicked: reportDialog.open()
        }
    }

    ImportReportDialog {
        id: reportDialog
        report: MediaLibrary.report
    }

    Menu {
        id: importMenu
        padding: Theme.xs

        background: Rectangle {
            implicitWidth: 200
            radius: Theme.radiusMd
            color: Theme.bgElevated
            border.width: 1
            border.color: Theme.borderDefault
        }

        DarkMenuItem { text: "Images and videos…"; onTriggered: filesDialog.open() }
        DarkMenuItem { text: "Folder…"; onTriggered: folderDialog.open() }
    }

    // A media item's title: the file's name without its extension.
    function titleOf(name: string): string {
        return name.replace(/\.[^.]*$/, "")
    }

    ServiceMenu {
        id: tileMenu
        objectName: "mediaTileMenu"
        property string assetId: ""
        property string mediaTitle: ""
        DarkMenuItem {
            objectName: "addMediaToService"
            text: "Add to service"
            enabled: tileMenu.serviceId !== ""
            onTriggered: ServiceList.addMedia(tileMenu.serviceId, tileMenu.assetId, tileMenu.mediaTitle, -1)
        }
        DarkMenuItem { text: "Delete…"; onTriggered: deleteDialog.ask() }
    }

    FileDialog {
        id: filesDialog
        title: "Choose images and videos to import"
        fileMode: FileDialog.OpenFiles
        nameFilters: ["Images and videos (*.jpg *.jpeg *.png *.heic *.heif *.tif *.tiff *.bmp *.gif *.webp *.mp4 *.mov *.m4v)"]
        onAccepted: MediaLibrary.importFiles(selectedFiles)
    }

    FolderDialog {
        id: folderDialog
        title: "Choose a folder of images and videos"
        onAccepted: MediaLibrary.importFiles([selectedFolder])
    }

    MediaDeleteDialog {
        id: deleteDialog
    }
}
