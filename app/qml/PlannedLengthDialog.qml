import QtQuick
import Visualis.Ui

// Sets a service item's planned length (#562), in place of Planning Center's length.
LengthDialog {
    id: dialog
    objectName: "plannedLengthDialog"
    title: "Planned Length"
    namePrefix: "plannedLength"

    property string serviceId: ""
    // The item's ServiceList.items entry when the dialog opened.
    property var item: null
    readonly property bool imported: (item?.importedLength ?? "") !== ""

    subject: item?.title ?? ""
    // The length in effect when the dialog opened. If it is saved unchanged, the item still follows
    // Planning Center.
    current: item?.plannedSeconds ?? 0
    zeroProblem: imported ? "Enter a length, or use Planning Center's." : ""
    note: imported ? "Planning Center: " + item.importedLength : ""
    noteName: "plannedLengthImported"
    resetText: imported ? "Use Planning Center's" : "No planned length"
    resetEnabled: (item?.ownPlannedSeconds ?? 0) > 0

    function openFor(service: string, entry: var) {
        serviceId = service
        item = entry
        openWith(current)
    }

    // 0 goes back to Planning Center's length, or to no length if Planning Center has none.
    onStoreRequested: length =>
        dialog.stored(ServiceList.setItemPlannedLength(serviceId, item.id, length), ServiceList.report)
}
