pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The library's presentations as a grid, one tile per deck showing its first slide (#491). The
// sidebar's filter filters the grid. The operator drags a tile into the service, or right-clicks
// it to add it there, export it or delete it. A deck that no service shows is marked Unused, and one
// button deletes all the Unused decks.
ColumnLayout {
    id: pane
    spacing: Theme.sm

    required property ItemActions actions

    // True while a tile is being dragged. The sidebar then keeps this pane shown beneath the
    // service, because hiding the pane would cancel the drag.
    property bool dragging: false

    // A presentation's Export… (#430).
    signal exportRequested(string presentationId, string title)
    signal slidesExportRequested(string presentationId, string title)   // Export Slides as Images… (#606)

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
            highlight: deleteTarget.picked ? Theme.accent : "transparent"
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

            DeleteTarget {
                id: deleteTarget
                anchors.fill: parent
                key: "presentation:" + tile.modelData.id
                onRequested: deleteDialog.ask(tile.modelData.id, tile.modelData.title)
            }

            PresentationDrag {
                anchors.fill: parent
                presentationId: tile.modelData.id
                presentationTitle: tile.modelData.title
                thumbnail: tile.modelData.thumbnail
                ghostWidth: tile.frame.width
                ghostHeight: tile.frame.height
                onDraggingChanged: pane.dragging = dragging
                // A reload during a drag rebuilds the tile, and the drag then ends and changes nothing.
                Component.onDestruction: if (dragging) pane.dragging = false
                onPressed: pane.forceActiveFocus()
                onClicked: DeleteKey.pick(deleteTarget)
            }

            MenuTarget {
                anchors.fill: parent
                key: "presentation:" + tile.modelData.id
                markInset: tile.cardInset
                menuFor: () => {
                    pane.forceActiveFocus()
                    tileMenu.presentationId = tile.modelData.id
                    tileMenu.presentationTitle = tile.modelData.title
                    return tileMenu
                }
            }
        }

        // Behind the rows, so this is the empty space.
        MenuTarget {
            parent: grid
            anchors.fill: parent
            z: -1
            key: "space:presentations"
            menuFor: () => {
                pane.forceActiveFocus()
                return spaceMenu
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

    ReportLine {
        id: reportLabel
        name: "presentationReport"
        Layout.fillWidth: true
        Layout.leftMargin: Theme.sm
        Layout.rightMargin: Theme.sm
        Layout.bottomMargin: Theme.sm
        text: PresentationLibrary.report
        onClosed: PresentationLibrary.clearReport()
    }

    ServiceMenu {
        id: tileMenu
        objectName: "presentationTileMenu"
        property string presentationId: ""
        property string presentationTitle: ""
        VMenuItem {
            objectName: "addPresentationToService"
            text: tileMenu.addToServiceText
            enabled: tileMenu.serviceId !== ""
            onTriggered: ServiceList.addStoredPresentation(tileMenu.serviceId, tileMenu.presentationId, -1)
        }
        VMenuItem {
            objectName: "exportPresentation"
            text: "Export…"
            enabled: !LibraryExporter.running
            onTriggered: pane.exportRequested(tileMenu.presentationId, tileMenu.presentationTitle)
        }
        VMenuItem {
            objectName: "exportPresentationSlides"
            text: "Export Slides as Images…"
            enabled: !SlideExporter.running
            onTriggered: pane.slidesExportRequested(tileMenu.presentationId, tileMenu.presentationTitle)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "deletePresentation"
            text: "Delete…"
            shortcutText: "\u232B"
            onTriggered: deleteDialog.ask(tileMenu.presentationId, tileMenu.presentationTitle)
        }
    }

    // A deck is imported into the open service, which also adds it to the library.
    ServiceMenu {
        id: spaceMenu
        objectName: "presentationSpaceMenu"
        component ImportItem: VMenuItem {
            enabled: spaceMenu.serviceId !== "" && !DeckImporter.busy
            toolTip: spaceMenu.serviceId === "" ? "Open a service first. The presentation is added to it." : ""
        }
        ImportItem {
            objectName: "spacePresentation"
            text: "Presentation…"
            onTriggered: pane.actions.addPresentation(spaceMenu.serviceId)
        }
        ImportItem {
            text: "Folder of slide images…"
            onTriggered: pane.actions.addSlideImages(spaceMenu.serviceId)
        }
        VMenuSeparator {}
        VMenuItem {
            text: deleteUnusedButton.text
            enabled: deleteUnusedButton.enabled
            onTriggered: unusedDialog.open()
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
