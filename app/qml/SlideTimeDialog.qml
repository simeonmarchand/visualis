import QtQuick
import Visualis.Ui

// Sets how long one slide, or several, of a service item stay, in place of the item's slide timer's length
// (#602).
LengthDialog {
    id: dialog
    objectName: "slideTimeDialog"
    title: "Time on Screen"
    namePrefix: "slideTime"

    // ShowSlideMenu's `timed` when the dialog opened.
    property var target: null
    readonly property int count: target?.keys.length ?? 0

    subject: !target ? "" : count > 1 ? count + " slides of " + target.item.title
        : target.slideNumber > 0 ? "Slide " + target.slideNumber + " of " + target.item.title
        : target.item.title
    // Slides that follow the item keep following it when nothing is changed. -1 if they differ.
    current: !target ? -1 : !target.hasOwn ? target.item.advanceSeconds : target.seconds > 0 ? target.seconds : -1
    zeroProblem: "Enter a length, or choose Same as the Others."
    note: "The item's slide timer sets the time for the others."
    resetText: "Same as the Others"
    resetEnabled: target?.hasOwn ?? false

    function openFor(slides: var) {
        target = slides
        openWith(slides.seconds > 0 ? slides.seconds : slides.item.advanceSeconds)
    }

    // 0 removes the slides' own time.
    onStoreRequested: length =>
        dialog.stored(ServiceList.setSlideTime(target.serviceId, target.item.id, target.keys, length), ServiceList.report)
}
