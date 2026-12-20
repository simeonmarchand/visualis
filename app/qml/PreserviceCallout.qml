import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Shown before going live (#354) when the pre-service check finds a problem with the open
// service, the displays or MIDI. The service list contains it, so it also appears in Show mode.
VCallout {
    id: callout
    objectName: "preserviceProblems"
    signal reviewRequested()

    visible: ServiceList.openId !== "" && PreserviceCheck.problems > 0
    compact: true
    icon: "alert-triangle"
    text: "Pre-service check: " + PreserviceCheck.summary
    font: Theme.fontCaption

    VButton {
        objectName: "preserviceReview"
        text: "Review…"
        variant: "secondary"
        compact: true
        focusPolicy: Qt.NoFocus
        onClicked: callout.reviewRequested()
    }
}
