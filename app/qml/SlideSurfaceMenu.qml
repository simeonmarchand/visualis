import QtQuick
import Visualis.Ui

// The right-click menu of a slide where no box is, on Edit's canvas (#571). Like the Slide tab, it changes every
// selected slide, or the slide on the canvas if none is selected.
VMenu {
    id: root

    required property SlideSession session
    property var activeSlide: null   // a previewSlides entry, or null
    property bool resettable: false

    signal slidePicked()   // comes before the item's action, which needs a selected slide
    signal backgroundRequested()

    function forSlide(): VMenu {
        resettable = session.resettableIn(session.regionId).slide ?? false
        return root
    }

    function act(action: var) {
        root.slidePicked()
        action()
    }

    VMenuItem {
        objectName: "slideBackgroundItem"
        text: "Background…"
        onTriggered: root.act(() => root.backgroundRequested())
    }
    VMenuItem {
        objectName: "clearSlideBackgroundItem"
        text: "Clear Slide Background"
        enabled: (root.activeSlide?.hasBackground ?? false) || root.session.slideBackgroundMixed
        onTriggered: root.act(() => root.session.setSlideBackground(""))
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "resetAllItem"
        text: "Reset All"
        enabled: root.resettable
        onTriggered: root.act(() => root.session.resetSlides())
    }
}
