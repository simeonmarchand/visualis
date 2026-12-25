import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// Sets a service item's slide timer (#377): how long each slide stays, and what follows the last slide.
LengthDialog {
    id: dialog
    objectName: "slideTimerDialog"
    title: "Slide Timer"
    namePrefix: "slideTimer"

    property string serviceId: ""
    // The item's ServiceList.items entry when the dialog opened.
    property var item: null
    property string then: "stay"
    readonly property bool hasTimer: (item?.advanceSeconds ?? 0) > 0
    readonly property var choices: [
        {value: "stay", text: "Stay", objectName: "slideTimerStay"},
        {value: "startOver", text: "Start over", objectName: "slideTimerStartOver"},
        {value: "nextItem", text: "Next item", objectName: "slideTimerNextItem"}
    ]

    subject: item?.title ?? ""
    current: hasTimer ? item.advanceSeconds : -1
    extraEdited: then !== item?.advanceThen
    zeroProblem: "Enter a length, or choose No Slide Timer."
    note: "Each slide stays this long, unless it has its own time."
    resetText: "No Slide Timer"
    resetEnabled: hasTimer

    function openFor(service: string, entry: var) {
        serviceId = service
        item = entry
        then = entry.advanceThen
        openWith(hasTimer ? current : 10)
    }

    // 0 removes the timer.
    onStoreRequested: length =>
        dialog.stored(ServiceList.setItemAdvance(serviceId, item.id, length, then), ServiceList.report)

    extraControls: [
        Text {
            text: "After the last slide"
            font: Theme.fontBody
            color: Theme.textPrimary
        },
        VSegmentedControl {
            objectName: "slideTimerThen"
            Layout.fillWidth: true
            model: dialog.choices
            currentIndex: dialog.choices.findIndex(c => c.value === dialog.then)
            onActivated: index => dialog.then = dialog.choices[index].value
        }
    ]
}
