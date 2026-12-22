pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The library's presentations as a grid, one tile per deck showing its first slide (#491). The
// sidebar's filter filters the grid. The operator drags a tile into the service, or right-clicks
// it to add it there or delete it. A deck that no service shows is marked Unused, and one
// button deletes all the Unused decks.
ColumnLayout {
    id: pane
    spacing: Theme.sm

    // True while a tile is being dragged. The sidebar then keeps this pane shown beneath the
    // service, because hiding the pane would cancel the drag.
    property bool dragging: false

    GridView {
        id: grid
        objectName: "presentationGrid"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: Theme.xs
        Layout.rightMargin: Theme.xs
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        cellWidth: Math.max(80, Math.floor(width / 2))
        cellHeight: Math.round((cellWidth - Theme.sm) * 9 / 16) + 30
        model: PresentationLibrary.presentations
        ScrollBar.vertical: VScrollBar {}

        delegate: LibraryTile {
            id: tile
            required property var modelData
            required property int index
            objectName: "presentationTile" + index
            width: grid.cellWidth
            height: grid.cellHeight
            thumbnail: modelData.thumbnail
            caption: modelData.title
            details: modelData.details
            // A click selects the tile only for the Delete key (#557).
            highlight: DeleteKey.picked === deleteTarget.key ? Theme.accent : "transparent"
            overlays: VBadge {
                objectName: "presentationUnused" + tile.index
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.margins: Theme.xs
                visible: tile.modelData.services === 0
                text: "Unused"
                tone: "neutral"
                filled: true
            }

            function setDeleteDialog() {
                deleteDialog.presentationId = modelData.id
                deleteDialog.presentationTitle = modelData.title
            }

            DeleteTarget {
                id: deleteTarget
                anchors.fill: parent
                key: "presentation:" + tile.modelData.id
                onRequested: {
                    tile.setDeleteDialog()
                    deleteDialog.ask()
                }
            }

            PresentationDrag {
                anchors.fill: parent
                presentationId: tile.modelData.id
                presentationTitle: tile.modelData.title
                thumbnail: tile.modelData.thumbnail
                ghostWidth: tile.frame.width
                ghostHeight: tile.frame.height
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onDraggingChanged: pane.dragging = dragging
                // A reload during a drag rebuilds the tile, and the drag then ends and changes nothing.
                Component.onDestruction: if (dragging) pane.dragging = false
                onPressed: pane.forceActiveFocus()
                onClicked: mouse => {
                    if (mouse.button !== Qt.RightButton) {
                        DeleteKey.pick(deleteTarget)
                        return
                    }
                    tileMenu.presentationId = tile.modelData.id
                    tile.setDeleteDialog()
                    tileMenu.popup()
                }
            }
        }

        LibraryEmptyState {
            anchors.centerIn: parent
            width: Math.max(0, parent.width - Theme.xl)
            visible: grid.count === 0
            searching: PresentationLibrary.search !== ""
            emptyText: "No presentations yet. Add a deck or PDF to a service to import it."
            noMatchText: "No presentation matches."
        }
    }

    VButton {
        id: deleteUnusedButton
        objectName: "deleteUnusedPresentations"
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: reportLabel.visible ? 0 : Theme.sm
        text: "Delete unused (" + PresentationLibrary.unusedCount + ")…"
        iconName: "trash"
        variant: "secondary"
        compact: true
        focusPolicy: Qt.NoFocus
        enabled: PresentationLibrary.unusedCount > 0
        onClicked: unusedDialog.open()
    }

    Label {
        id: reportLabel
        objectName: "presentationReport"
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: Theme.sm
        visible: text !== ""
        text: PresentationLibrary.report
        wrapMode: Text.WordWrap
        font: Theme.fontCaption
        color: Theme.textSecondary
    }

    ServiceMenu {
        id: tileMenu
        objectName: "presentationTileMenu"
        property string presentationId: ""
        VMenuItem {
            objectName: "addPresentationToService"
            text: tileMenu.addToServiceText
            enabled: tileMenu.serviceId !== ""
            onTriggered: ServiceList.addStoredPresentation(tileMenu.serviceId, tileMenu.presentationId, -1)
        }
        VMenuItem {
            objectName: "deletePresentation"
            text: "Delete…"
            shortcutText: "\u232B"
            onTriggered: deleteDialog.ask()
        }
    }

    PresentationDeleteDialog {
        id: deleteDialog
    }

    DeleteConfirm {
        id: unusedDialog
        objectName: "deleteUnusedDialog"
        title: PresentationLibrary.unusedCount === 1 ? "Delete 1 unused presentation?"
                                                     : "Delete " + PresentationLibrary.unusedCount + " unused presentations?"
        onAccepted: PresentationLibrary.removeUnused()

        contentItem: VCallout {
            tone: "neutral"
            text: "No service shows them. Their slides are removed from the library."
        }
    }
}
