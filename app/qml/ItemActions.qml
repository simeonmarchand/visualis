pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import Visualis.Ui

// What the operator can do to a service's items from a menu, a key or a drop, with the dialogs that ask for more
// (#570). The sidebar and Show share one of these through ItemMenus.
Item {
    id: actions

    readonly property alias backgroundPicker: backgroundPicker

    // Used by the menus' Remove from service and by the Delete key (#557). It asks first only when the
    // item is live.
    function removeItem(serviceId: string, itemId: string, title: string) {
        if (itemId === LiveState.itemId)
            removeLiveDialog.ask(serviceId, itemId, title)
        else
            ServiceList.removeItem(serviceId, itemId)
    }

    // The menu's Choose media… and a file dropped on the item both use this (#622). `edit` makes the change.
    function changeItemFile(item: var, edit: var) {
        itemMediaDialog.run("Change the file of \"" + item.title + "\"?", "Change",
                            () => AirGuard.mediaItem === item.id, edit)
    }

    // Used by the menu's Clear media and Clear missing media (#622). `edit` makes the change.
    function clearItemFile(item: var, edit: var) {
        itemMediaDialog.run("Clear the file of \"" + item.title + "\"?", "Clear",
                            () => AirGuard.mediaItem === item.id, edit)
    }

    function editText(serviceId: string, item: var) {
        actions.ask("Edit text slide", "Title", true, item.title,
                    (name, body) => ServiceList.editText(serviceId, item.id, name, body), { body: item.body })
    }

    // Over the song's and its groups' own, for this service only (#99).
    function pickBackground(serviceId: string, item: var) {
        backgroundPicker.pick(item.backgroundId, id => ServiceList.setItemBackground(serviceId, item.id, id))
    }

    // The file of a media item, or of a plain plan item such as "Welcome" (#622).
    function pickMedia(serviceId: string, item: var) {
        itemMediaPicker.pick(item.mediaId, id => actions.changeItemFile(
                                 item, () => ServiceList.fillWithMedia(serviceId, item.id, id)))
    }

    function askPlannedLength(serviceId: string, item: var) {
        plannedLengthDialog.openFor(serviceId, item)
    }

    function askSlideTimer(serviceId: string, item: var) {
        slideTimerDialog.openFor(serviceId, item)
    }

    function renameHeader(serviceId: string, itemId: string, title: string) {
        headerNameDialog.serviceId = serviceId
        headerNameDialog.itemId = itemId
        headerNameDialog.initialName = title
        headerNameDialog.open()
    }

    // Each of these adds an item to a service after the selected one.
    function addSong() {
        songPicker.open()
    }
    function addHeader(serviceId: string) {
        actions.ask("New header", "Header, e.g. Worship", false, "",
                    name => ServiceList.addHeader(serviceId, name))
    }
    function addText(serviceId: string) {
        actions.ask("New text slide", "Title", true, "",
                    (name, body) => ServiceList.addText(serviceId, name, body))
    }
    // A reading (#206): its reference is read as it's typed, and OK waits until it reads.
    function addReading(serviceId: string) {
        actions.ask("New reading", "e.g. Romans 8:28-39", false, "",
                    reference => ServiceList.addScripture(serviceId, reference, -1),
                    {
                        label: "Reference",
                        check: text => {
                            const r = BibleLibrary.checkReference(text)
                            return { ok: r.ok, message: r.ok ? r.reference + " (" + BibleLibrary.defaultTranslation + ")"
                                                             : text.trim() === "" ? "" : r.error }
                        }
                    })
    }
    // A deck or PDF, which the importer turns into slides (#345, #344).
    function addPresentation(serviceId: string) {
        deckDialog.serviceId = serviceId
        deckDialog.open()
    }
    // A folder of PNG or JPEG slides exported by the program that made the deck. The slides
    // keep the deck's fonts (#515).
    function addSlideImages(serviceId: string) {
        slideImagesDialog.serviceId = serviceId
        slideImagesDialog.open()
    }

    // Makes the song of an unresolved item from pasted lyrics.
    function pasteSongFor(serviceId: string, item: var) {
        pasteDialog.forServiceId = serviceId
        pasteDialog.forItemId = item.id
        pasteDialog.initialTitle = item.title
        pasteDialog.open()
    }

    property var pendingChoice: null
    // `options`: {label, body, check} as NameDialog's nameLabel, initialBody and check; all optional.
    function ask(title: string, placeholder: string, withBody: bool, initial: string, then: var, options: var) {
        nameDialog.title = title
        nameDialog.placeholder = placeholder
        nameDialog.withBody = withBody
        nameDialog.initialName = initial
        nameDialog.initialBody = options?.body ?? ""
        nameDialog.nameLabel = options?.label ?? (withBody ? "Title" : "Name")
        nameDialog.check = options?.check ?? null
        nameDialog.problem = ""
        actions.pendingChoice = then
        nameDialog.open()
    }
    // The name was refused, so its dialog stays open and says why.
    function refuseName(reason: string) {
        nameDialog.problem = reason
    }

    NameDialog {
        id: nameDialog
        objectName: "serviceNameDialog"
        onChosen: (name, body) => {
            if (actions.pendingChoice)
                actions.pendingChoice(name, body)
        }
    }

    NameDialog {
        id: headerNameDialog
        objectName: "headerNameDialog"
        title: "Rename header"
        placeholder: "Header, e.g. Worship"
        property string serviceId: ""
        property string itemId: ""
        onChosen: name => ServiceList.renameHeader(serviceId, itemId, name)
    }

    // Shows on the next slide, not at once: a background changes only when a slide does.
    QtObject {
        readonly property BackgroundPicker picker: BackgroundPicker {
            id: backgroundPicker
            objectName: "serviceBackgroundPicker"
            parent: actions.Overlay.overlay ? actions.Overlay.overlay : actions
            anchors.centerIn: parent
            margins: Theme.sm
        }
    }

    QtObject {
        readonly property BackgroundPicker picker: BackgroundPicker {
            id: itemMediaPicker
            objectName: "itemMediaPicker"
            title: "Choose Media"
            offersNone: false
            offersColor: false
            parent: actions.Overlay.overlay ? actions.Overlay.overlay : actions
            anchors.centerIn: parent
            margins: Theme.sm
        }
    }

    SongPicker { id: songPicker }
    PlannedLengthDialog { id: plannedLengthDialog }
    SlideTimerDialog { id: slideTimerDialog }

    FileDialog {
        id: deckDialog
        objectName: "deckDialog"
        property string serviceId
        title: "Choose a presentation"
        nameFilters: DeckImporter.nameFilters
        onAccepted: DeckImporter.importDeck(serviceId, selectedFile, -1)
    }

    FolderDialog {
        id: slideImagesDialog
        objectName: "slideImagesDialog"
        property string serviceId
        title: "Choose a folder of slide images"
        onAccepted: DeckImporter.importDeck(serviceId, selectedFolder, -1)
    }

    PasteSongDialog {
        id: pasteDialog
        objectName: "resolvePasteDialog"
        property string forServiceId: ""
        property string forItemId: ""
        onCreated: songId => ServiceList.linkPastedSong(pasteDialog.forServiceId, pasteDialog.forItemId, songId)
    }

    DeleteConfirm {
        id: removeLiveDialog
        objectName: "removeLiveItemDialog"
        property string serviceId: ""
        property string itemId: ""
        property string itemTitle: ""
        function ask(service: string, item: string, name: string) {
            serviceId = service
            itemId = item
            itemTitle = name
            open()
        }
        title: "Remove \"" + itemTitle + "\" from the service?"
        message: "It's live. What's on screen now stays."
        acceptText: "Remove"
        onAccepted: ServiceList.removeItem(serviceId, itemId)
    }

    // Asks the operator before the file of the item on screen changes (#622).
    AirEditDialog {
        id: itemMediaDialog
        objectName: "itemMediaDialog"
        details: "It's live. What's on screen now stays until you take a slide live."
        acceptVariant: "secondary"   // the screen doesn't change
    }
}
