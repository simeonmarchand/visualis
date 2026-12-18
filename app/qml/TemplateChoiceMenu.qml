pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The item menu's submenu for one template choice: an entry for none of the item's own, then
// `templates` ({id, name} from TemplateLibrary), with the `chosen` one checked.
VMenu {
    id: choiceMenu

    property string chosen: ""   // a template id; "" for none
    property string ownText
    property string ownObjectName
    property string entryObjectNamePrefix   // followed by the template's id
    property var templates: []
    property bool canChoose: true

    signal chose(string templateId)   // "" for none

    minimumWidth: 200

    VMenuItem {
        objectName: choiceMenu.ownObjectName
        text: choiceMenu.ownText
        inChoiceList: true
        chosen: choiceMenu.chosen === ""
        enabled: choiceMenu.canChoose
        onTriggered: choiceMenu.chose("")
    }
    VMenuSeparator {}
    Instantiator {
        model: choiceMenu.templates
        delegate: VMenuItem {
            required property var modelData
            objectName: choiceMenu.entryObjectNamePrefix + modelData.id
            text: modelData.name
            inChoiceList: true
            chosen: choiceMenu.chosen === modelData.id
            enabled: choiceMenu.canChoose
            onTriggered: choiceMenu.chose(modelData.id)
        }
        onObjectAdded: (index, object) => choiceMenu.insertItem(index + 2, object)
        onObjectRemoved: (index, object) => choiceMenu.removeItem(object)
    }
}
