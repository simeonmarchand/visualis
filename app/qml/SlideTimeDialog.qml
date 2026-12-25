import QtQuick
import Visualis.Ui

// Sets how long one or more slides of a service item stay on screen, in place of the length in the item's
// slide timer (#602).
LengthDialog {
    id: dialog
    objectName: "slideTimeDialog"
    title: "Time on Screen"
    namePrefix: "slideTime"

    // The value of ShowSlideMenu's `itemSlides` when the dialog opened.
    property var target: null
    readonly property int count: target?.keys.length ?? 0

    subject: !target ? "" : count > 1 ? count + " slides of " + target.item.title
        : target.slideNumber > 0 ? "Slide " + target.slideNumber + " of " + target.item.title
        : target.item.title
    // If the operator changes nothing, slides that follow the item still follow it. -1 if their times differ.
    current: target ? target.ownSeconds || target.item.advanceSeconds : -1
    zeroProblem: "Enter a length, or choose Same as the Others."
    note: "The item's slide timer sets the time for the others."
    resetText: "Same as the Others"
    resetEnabled: (target?.ownSeconds ?? 0) !== 0

    function openFor(slides: var) {
        target = slides
        openWith(slides.ownSeconds > 0 ? slides.ownSeconds : slides.item.advanceSeconds)
    }

    // 0 removes the slides' own time.
    onStoreRequested: length =>
        dialog.stored(ServiceList.setSlideTime(target.serviceId, target.item.id, target.keys, length), ServiceList.report)
}
