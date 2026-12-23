pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The menu for choosing a slide's label (#405). It lists None, the labels in the library's list, and
// Edit labels…. Show's and Edit's slide menus have it as a submenu, and the slide inspector's Label
// button opens it.
ChoiceMenu {
    id: labelMenu

    property var settings: ({})   // the slides' SlideSettings
    readonly property var slideLabel: settings.label ?? ({})   // {id, name}, or {} for none

    signal chose(var slideLabel)   // {id, name}, or {} for none
    signal editLabelsRequested()

    title: mixed ? "Label (mixed)" : "Label"
    minimumWidth: 180
    chosen: slideLabel.id ?? ""
    mixed: settings.labelMixed === true
    noneText: "None"
    noneObjectName: "slideLabelNone"
    entryObjectNamePrefix: "slideLabel_"
    entries: SlideLabels.entries
    unlistedEntry: slideLabel   // a label deleted from the list, under the name the slide stored
    onPicked: entry => labelMenu.chose(entry.id === "" ? {} : { id: entry.id, name: entry.name })

    VMenuSeparator {}
    VMenuItem {
        objectName: "slideLabelEdit"
        text: "Edit labels…"
        onTriggered: labelMenu.editLabelsRequested()
    }
}
