pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A submenu for one choice from a list, such as a template (TemplateChoiceMenu) or a slide label
// (SlideLabelMenu). Its first entry means none. The chosen entry is checked. Items declared inside the
// submenu go after the list.
VMenu {
    id: choiceMenu

    property string chosen: ""   // an entry's id; "" for none
    property bool mixed: false   // several slides with different choices (#567), so none is checked
    property string noneText
    property string noneObjectName
    property string entryObjectNamePrefix   // followed by the entry's id
    // Each is {id, name}. It has a `color` if the menu shows a swatch, and a `label` if the menu shows other words
    // than the name.
    property var entries: []
    // The entry to list for `chosen` when `entries` doesn't have it. It is checked and comes last.
    property var unlistedEntry: ({ id: chosen, name: "Missing" })
    property bool canChoose: true

    // This is separate from `entries`, so choosing an entry doesn't rebuild the list during the click.
    // Rebuilding the entries would leave the menu open.
    readonly property var unlistedChosen: mixed || chosen === "" || entries.some(e => e.id === chosen)
        ? [] : [unlistedEntry]

    signal picked(var entry)   // one of the entries, or {id: "", name: ""} for none

    VMenuItem {
        objectName: choiceMenu.noneObjectName
        text: choiceMenu.noneText
        inChoiceList: true
        chosen: !choiceMenu.mixed && choiceMenu.chosen === ""
        enabled: choiceMenu.canChoose
        onTriggered: choiceMenu.picked({ id: "", name: "" })
    }
    VMenuSeparator {}
    Component {
        id: entry
        VMenuItem {
            required property var modelData
            objectName: choiceMenu.entryObjectNamePrefix + modelData.id
            text: modelData.label ?? modelData.name
            swatch: modelData.color ? modelData.color : "transparent"
            inChoiceList: true
            chosen: !choiceMenu.mixed && choiceMenu.chosen === modelData.id
            enabled: choiceMenu.canChoose
            onTriggered: choiceMenu.picked(modelData)
        }
    }
    Instantiator {
        id: listed
        model: choiceMenu.entries
        delegate: entry
        onObjectAdded: (index, object) => choiceMenu.insertItem(index + 2, object)
        onObjectRemoved: (index, object) => choiceMenu.removeItem(object)
    }
    Instantiator {
        model: choiceMenu.unlistedChosen
        delegate: entry
        onObjectAdded: (index, object) => choiceMenu.insertItem(listed.count + 2 + index, object)
        onObjectRemoved: (index, object) => choiceMenu.removeItem(object)
    }
}
