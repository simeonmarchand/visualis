pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The submenu for a service item's template, for this service only (#95). The song keeps its own template.
TemplateChoiceMenu {
    id: templateMenu

    property string serviceId: ""
    property var item: null   // as ServiceList.items has it
    // The kind of template the item draws with, from templateKindFor.
    readonly property string kind: item?.templateKind ?? "lyrics"

    title: "Template"
    chosen: item?.templateId ?? ""
    noneText: ({ scripture: "The reading's default", title: "The built-in Title" })[kind] ?? "The song's own"
    canChoose: item !== null
    // Lists templates of the item's own kind, so a reading's attribution has a region to go in.
    // If the item already uses a template of another kind, the menu lists and checks that one too,
    // so the operator sees it. A text item made before title templates existed can use one (#363).
    entries: {
        const kind = templateMenu.kind
        // The "The built-in Title" entry above is already that template. Text items can
        // also use a lower-third template, to show on the lower-third layer (#385).
        const ofKind = { scripture: TemplateLibrary.scriptureEntries,
                         title: TemplateLibrary.titleEntries.filter(t => !t.builtIn)
                             .concat(TemplateLibrary.lowerThirdEntries) }
        return ofKind[kind] ?? TemplateLibrary.entries.filter(t => t.kind === kind)
    }
    onChose: templateId => ServiceList.setItemTemplate(serviceId, item.id, templateId)
}
