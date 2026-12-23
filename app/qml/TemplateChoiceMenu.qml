pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A submenu for one template choice, in the item menu or Show's slide menu (#531). Its first
// entry means no template of its own. The other entries list `entries` as {id, name} from
// TemplateLibrary.
ChoiceMenu {
    id: templateMenu

    // Where the menu finds the chosen template when `entries` doesn't list it, so the operator sees what
    // the item uses. If the template isn't there either, the menu shows "Missing template".
    property var allTemplates: TemplateLibrary.entries.concat(TemplateLibrary.scriptureEntries,
                                                              TemplateLibrary.titleEntries,
                                                              TemplateLibrary.lowerThirdEntries)

    signal chose(string templateId)   // "" for none

    minimumWidth: 200
    unlistedEntry: allTemplates.find(t => t.id === chosen) ?? { id: chosen, name: "Missing template" }
    onPicked: entry => templateMenu.chose(entry.id)
}
