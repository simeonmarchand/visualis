pragma ComponentBehavior: Bound

import QtQuick
import Visualis.Ui

// The dialog always asks before deleting, as deleting media does (#491). When a service shows
// the presentation, the dialog names those services, because their items will show nothing. When
// it couldn't check, it says so.
DeleteConfirm {
    id: deleteDialog
    objectName: "presentationDeleteDialog"

    property string presentationId: ""
    property string presentationTitle: ""
    property var users: []   // undefined when the library couldn't be read

    function ask(id: string, title: string) {
        presentationId = id
        presentationTitle = title
        users = PresentationLibrary.usedBy(presentationId)
        open()
    }

    title: "Delete \"" + presentationTitle + "\"?"

    onAccepted: PresentationLibrary.remove(presentationId)

    contentItem: VCallout {
        objectName: "presentationDeleteText"
        tone: deleteDialog.users?.length === 0 ? "neutral" : "danger"
        icon: deleteDialog.users?.length === 0 ? "" : "alert-triangle"
        text: deleteDialog.users === undefined
              ? "Visualis couldn't check what uses it. If something does, nothing will show in its place."
              : deleteDialog.users.length === 0
              ? "Its slides are removed from the library."
              : "It's used by " + deleteDialog.users.join(", ") + ". Nothing will show in its place."
    }
}
