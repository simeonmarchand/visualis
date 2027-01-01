pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// These menu items let the operator pick one choice from a list (#572). The current choice is checked. ChoiceMenu is
// a whole submenu that also has an item for none.
//
// The list and the check stay as they were when the menu opened, so no item moves under the pointer. The choices can
// change while the menu is open, for example when a display is plugged in.
Repeater {
    id: items

    required property VMenu menu      // the menu that the items are in
    required property var entries     // each is {id, name}
    required property var chosen      // the current entry's id. It's undefined if none is checked.
    required property string entryObjectNamePrefix   // followed by the entry's id
    // Returns why the entry with this id can't be picked now, or "". That entry is dimmed and says so in its tooltip.
    property var refusalOf: id => ""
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
        toolTip: items.refusalOf(modelData.id)
        enabled: toolTip === ""
        onTriggered: items.picked(modelData.id)
    }
}
