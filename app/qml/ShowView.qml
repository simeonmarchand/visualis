pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Show mode: the whole open service (#156), or the library song the operator picked.
Rectangle {
    id: view
    objectName: "showView"
    color: Theme.bgPanel

    // The view contract every mode's view keeps (#154).
    property bool available: true
    readonly property bool dialogOpen: false
    function commitPending() {}

    signal editRequested(string songId)

    // What the toolbar names: the item or song shown, and where it's from.
    readonly property string title: slideGrid.title !== "" ? slideGrid.title
        : (ServiceList.openTitle !== "" ? ServiceList.openTitle : "Visualis")
    readonly property string subtitle: {
        const parts = []
        if (slideGrid.showsItem && ServiceList.openTitle !== "")
            parts.push(ServiceList.openTitle)
        else if (slideGrid.title !== "")
            parts.push("Library")
        const count = slideGrid.slides ? slideGrid.slides.length : 0
        if (count > 0)
            parts.push(count === 1 ? "1 slide" : count + " slides")
        return parts.join("  \u00b7  ")
    }

    readonly property bool showsService: ServiceList.openId !== "" && !ServiceList.showsLibrarySong

    ServiceGridView {
        id: serviceGrid
        anchors.fill: parent
        anchors.topMargin: Theme.md
        visible: view.showsService
        onEditRequested: songId => view.editRequested(songId)
    }

    SlideGrid {
        id: slideGrid
        visible: !view.showsService
        readonly property bool showsItem: ServiceList.inGrid
        anchors.fill: parent
        anchors.margins: Theme.md
        title: showsItem ? ServiceList.selectedTitle : SongLibrary.selectedTitle
        slides: showsItem ? ServiceList.selectedSlides : SongLibrary.selectedSlides
        songId: showsItem ? ServiceList.selectedSongId : SongLibrary.selectedId
        // A song live from a service item may use another arrangement than the
        // library's, so it's only the live one here when it's the same item.
        showingLive: showsItem ? LiveState.itemId !== "" && LiveState.itemIndex === ServiceList.selectedIndex
                               : LiveState.songId !== "" && LiveState.itemId === ""
                                 && LiveState.songId === SongLibrary.selectedId
        onTileClicked: index => {
            if (showingLive)
                Commands.run("goto_slide", index)
            else if (showsItem)
                Commands.run("goto_item", [ServiceList.selectedIndex, index])
            else
                SongLibrary.goLive(index)   // a library song isn't a service item: no command names it
        }
        onEditRequested: songId => view.editRequested(songId)
    }
}
