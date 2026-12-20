import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Before going live (#354): the pre-service check found something wrong with the open service,
// the displays or MIDI. The service list shows it, so it's there in Show mode too.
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
