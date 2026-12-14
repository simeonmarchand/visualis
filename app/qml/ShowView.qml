pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// Show mode: the whole open service (#156), or the library song the operator picked.
Rectangle {
    id: view
    objectName: "showView"
    color: Theme.bgPanel

    // The view contract every mode's view keeps (#154).
    property bool available: true
    function commitPending() {}

    signal editRequested(string songId)
    signal readingEditRequested(string itemId)   // #206

    // What the toolbar names: the service, or the library song shown.
    readonly property string title: showsService ? ServiceList.openTitle
        : (slideGrid.title !== "" ? slideGrid.title : "Visualis")
    readonly property string subtitle: {
        if (showsService)
            return ServiceList.totals   // as the sidebar counts them: headers aren't items (#409)
        const parts = []
        if (slideGrid.title !== "")
            parts.push("Library")
        const count = slideGrid.slides ? slideGrid.slides.length : 0
        if (count > 0)
            parts.push(count === 1 ? "1 slide" : count + " slides")
        return parts.join("  \u00b7  ")
    }

    readonly property bool showsService: ServiceList.openId !== "" && !ServiceList.showsLibrarySong

    // What's on screen when it isn't from this service: another service's item (still up after
    // that one was closed for this) or a library song. Next steps through that, not this
    // service, until something here goes live, so the operator is told. "" otherwise.
    readonly property string liveElsewhereText: {
        if (LiveState.itemId === "")
            return LiveState.songId !== "" ? "Live: " + LiveState.songTitle + ", from the library" : ""
        const id = LiveState.liveServiceId
        if (id === "" || id === ServiceList.openId)
            return ""
        const service = ServiceList.services.find(s => s.id === id)
        return service ? "Live: " + service.title : ""
    }

    VCallout {
        id: liveElsewhere
        objectName: "liveElsewhere"
        visible: view.showsService && text !== ""
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.md
        compact: true
        tone: "live"
        icon: "monitor"
        text: view.liveElsewhereText
        font: Theme.fontBodyMedium
        singleLine: true
    }

    ServiceGridView {
        id: serviceGrid
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: serviceBar.top
        anchors.top: liveElsewhere.visible ? liveElsewhere.bottom : parent.top
        anchors.topMargin: Theme.md
        visible: view.showsService
        onEditRequested: songId => view.editRequested(songId)
        onReadingEditRequested: itemId => view.readingEditRequested(itemId)
    }

    // The view buttons and the grid's tile size control go under the service, as in ProPresenter
    // (#410).
    Rectangle {
        id: serviceBar
        objectName: "serviceBar"
        // The bar is opaque and stacked above the grid, so nothing the grid draws past its edge
        // shows here.
        z: 1
        color: Theme.bgPanel
        visible: view.showsService
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: visible ? 36 : 0

        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            height: 1
            color: Theme.borderSubtle
        }

        RowLayout {
            anchors.right: parent.right
            anchors.rightMargin: Theme.md
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.sm

            ThumbnailSizeControl {
                namePrefix: "service"
                visible: serviceGrid.gridView
                from: ServiceGridSettings.minTileWidth
                to: ServiceGridSettings.maxTileWidth
                value: ServiceGridSettings.tileWidth
                onMoved: size => ServiceGridSettings.tileWidth = size
            }

            VSegmentedControl {
                id: viewPicker
                objectName: "serviceViewPicker"
                compact: true
                // Not focusable, so the arrow keys keep stepping through slides after a click here.
                segmentFocusPolicy: Qt.NoFocus
                model: [
                    { icon: "show", tooltip: "Grid", value: ServiceGridSettings.Grid, objectName: "serviceViewGrid" },
                    { icon: "list", tooltip: "List", value: ServiceGridSettings.List, objectName: "serviceViewList" },
                    { icon: "type", tooltip: "Text", value: ServiceGridSettings.Text, objectName: "serviceViewText" }
                ]
                currentIndex: model.findIndex(entry => entry.value === ServiceGridSettings.view)
                onActivated: index => ServiceGridSettings.view = model[index].value
            }
        }
    }

    // A library song the operator picked (the whole service shows its items).
    SlideGrid {
        id: slideGrid
        visible: !view.showsService
        anchors.fill: parent
        anchors.margins: Theme.md
        title: SongLibrary.selectedTitle
        slides: SongLibrary.selectedSlides
        songId: SongLibrary.selectedId
        // A song live from a service item may use another arrangement than the library's,
        // so it's only the live one here when it went live from the library.
        showingLive: LiveState.songId !== "" && LiveState.itemId === "" && LiveState.songId === SongLibrary.selectedId
        onTileClicked: index => {
            if (showingLive)
                Commands.run("goto_slide", index)
            else
                SongLibrary.goLive(index)   // a library song isn't a service item: no command names it
        }
        onEditRequested: songId => view.editRequested(songId)
    }
}
