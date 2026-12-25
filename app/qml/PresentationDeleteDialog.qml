pragma ComponentBehavior: Bound

import QtQuick
import Visualis.Ui

// The dialog always asks before deleting, as deleting media does (#491). When a service shows
// the presentation, the dialog names those services, because their items will show nothing. When
// the dialog couldn't check, it says so.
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

    contentItem: UsageCallout {
        objectName: "presentationDeleteText"
        users: deleteDialog.users ?? []
        unchecked: deleteDialog.users === undefined
        unusedText: "Its slides are removed from the library."
    }
}
