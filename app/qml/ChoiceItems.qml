pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The items of a menu that pick one from a list (#572). The current one is checked. ChoiceMenu is a whole submenu that
// also has an item for none.
//
// The list and the check stay as they were when the menu opened, so no item moves under the pointer. For example, a
// display can be plugged in meanwhile.
Repeater {
    id: items

    required property VMenu menu      // the menu that the items are in
    required property var entries     // each is {id, name}
    required property var chosen      // the current entry's id. It's undefined if none is checked.
    required property string entryObjectNamePrefix   // followed by the entry's id
    signal picked(string id)

    property var shownEntries: []
    Binding on shownEntries {
        when: !items.menu.visible
        value: items.entries
        restoreMode: Binding.RestoreNone
    }
    property var shownChosen
    Binding on shownChosen {
        when: !items.menu.visible
        value: items.chosen
        restoreMode: Binding.RestoreNone
    }

    model: shownEntries
    delegate: VMenuItem {
        required property var modelData
        objectName: items.entryObjectNamePrefix + modelData.id
        text: modelData.name
        inChoiceList: true
        chosen: modelData.id === items.shownChosen
        onTriggered: items.picked(modelData.id)
    }
}
