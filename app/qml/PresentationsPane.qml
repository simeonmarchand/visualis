pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The library's presentations (#491): a grid of decks by their first slide, filtered by the
// sidebar's filter. Drag a tile into the service, or right-click it to add it there or delete it.
// A deck no service shows is marked Unused, and one button deletes all of those.
ColumnLayout {
    id: pane
    spacing: Theme.sm

    // A tile is being dragged. The sidebar then keeps this pane shown beneath the service, because
    // hiding the pane would cancel the drag.
    property bool dragging: false

    // Saving a deck into a service that isn't open signals nothing, so the list is read again
    // whenever it comes into view.
    onVisibleChanged: if (visible) PresentationLibrary.reload()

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

        delegate: Item {
            id: tile
            required property var modelData
            required property int index
            objectName: "presentationTile" + index
            width: grid.cellWidth
            height: grid.cellHeight

            Rectangle {
                anchors.fill: parent
                anchors.margins: Theme.xs
                radius: Theme.radiusSm
                color: hover.hovered ? Theme.bgSurfaceHover : Theme.bgSurface
                border.width: 1
                border.color: hover.hovered ? Theme.borderStrong : Theme.borderSubtle
                clip: true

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
                        asynchronous: true   // decoding a full-size slide never holds up the window
                        sourceSize.width: 320
                    }

                    VBadge {
                        objectName: "presentationUnused" + tile.index
                        anchors.left: parent.left
                        anchors.top: parent.top
                        anchors.margins: Theme.xs
                        visible: tile.modelData.services === 0
                        text: "Unused"
                        tone: "neutral"
                        filled: true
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
                    text: tile.modelData.title
                    elide: Text.ElideMiddle
                    font: Theme.fontCaption
                    color: hover.hovered ? Theme.textPrimary : Theme.textSecondary
                }
            }

            PresentationDrag {
                id: dragged
                anchors.fill: parent
                presentationId: tile.modelData.id
                presentationTitle: tile.modelData.title
                thumbnail: tile.modelData.thumbnail
                ghostWidth: frame.width
                ghostHeight: frame.height
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onDraggingChanged: pane.dragging = dragging
                // A reload mid-drag rebuilds the tile, and its drag then ends without a change.
                Component.onDestruction: if (dragging) pane.dragging = false
                onPressed: pane.forceActiveFocus()
                onClicked: mouse => {
                    if (mouse.button !== Qt.RightButton)
                        return
                    tileMenu.presentationId = tile.modelData.id
                    deleteDialog.presentationId = tile.modelData.id
                    deleteDialog.presentationTitle = tile.modelData.title
                    tileMenu.popup()
                }
            }

            VTooltip {
                visible: hover.hovered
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
                name: PresentationLibrary.search !== "" ? "search" : "image"
                size: 22
                color: Theme.textTertiary
            }

            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font: Theme.fontCaption
                color: Theme.textSecondary
                text: PresentationLibrary.search !== ""
                      ? "No presentation matches."
                      : "No presentations yet. Add a deck or PDF to a service to import it."
            }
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
