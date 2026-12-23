pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A submenu for one template choice, in the item menu or Show's slide menu (#531). Its first
// entry means no template of its own. The other entries list `templates` as {id, name} from
// TemplateLibrary, and the `chosen` one is checked.
VMenu {
    id: choiceMenu

    property string chosen: ""   // a template id; "" for none
    property bool mixed: false   // several slides with different choices (#567), so none is checked
    property string ownText
    property string ownObjectName
    property string entryObjectNamePrefix   // followed by the template's id
    property var templates: []
    // Where the chosen template is found when `templates` doesn't list it. It's then listed last,
    // checked, so the operator sees what the item uses: as "Missing template" if it isn't there.
    property var allTemplates: TemplateLibrary.entries.concat(TemplateLibrary.scriptureEntries,
                                                              TemplateLibrary.titleEntries,
                                                              TemplateLibrary.lowerThirdEntries)
    property bool canChoose: true

    // Kept apart from `templates`, so choosing one doesn't rebuild the list under the click: the
    // rebuilt entries would leave the menu open.
    readonly property var unlistedChosen: {
        if (choiceMenu.mixed || choiceMenu.templates.some(t => t.id === choiceMenu.chosen))
            return []
        if (choiceMenu.chosen === "")
            return []
        const found = choiceMenu.allTemplates.find(t => t.id === choiceMenu.chosen)
        return [found ?? { id: choiceMenu.chosen, name: "Missing template" }]
    }

    signal chose(string templateId)   // "" for none

    minimumWidth: 200

    VMenuItem {
        objectName: choiceMenu.ownObjectName
        text: choiceMenu.ownText
        inChoiceList: true
        chosen: !choiceMenu.mixed && choiceMenu.chosen === ""
        enabled: choiceMenu.canChoose
        onTriggered: choiceMenu.chose("")
    }
    VMenuSeparator {}
    Component {
        id: entry
        VMenuItem {
            required property var modelData
            objectName: choiceMenu.entryObjectNamePrefix + modelData.id
            text: modelData.name
            inChoiceList: true
            chosen: !choiceMenu.mixed && choiceMenu.chosen === modelData.id
            enabled: choiceMenu.canChoose
            onTriggered: choiceMenu.chose(modelData.id)
        }
    }
    Instantiator {
        id: listed
        model: choiceMenu.templates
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
