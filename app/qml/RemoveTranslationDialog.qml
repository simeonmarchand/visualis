import Visualis.Ui

// Asks before an installed Bible translation is removed (#418), and names the services with a
// reading that chose it.
DeleteConfirm {
    id: dialog
    objectName: "removeTranslationDialog"

    property string abbrev: ""
    property var users: []   // undefined when the library couldn't be read

    readonly property string alsoDefault: abbrev !== BibleLibrary.defaultTranslation ? ""
        : " It's the default translation, so " + BibleLibrary.standardTranslation + " becomes the default."

    function ask(translation: string) {
        abbrev = translation
        users = BibleInstaller.usedBy(translation)
        open()
    }

    title: "Remove " + abbrev + "?"
    acceptText: "Remove"
    onAccepted: BibleInstaller.remove(abbrev)

    contentItem: UsageCallout {
        objectName: "removeTranslationText"
        users: dialog.users ?? []
        unchecked: dialog.users === undefined
        consequence: "Its readings will show " + BibleLibrary.fallbackTranslation + " instead." + dialog.alsoDefault
        unusedText: "Its text is removed from this library. You can install it again from its file." + dialog.alsoDefault
    }
}
