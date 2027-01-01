pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The submenu for the look of a reading's reference (#417). The chosen template's reference region draws the reference.
TemplateChoiceMenu {
    property string serviceId: ""
    property var item: null   // as ServiceList.items has it

    title: "Reference"
    enabled: item?.kind === "scripture"
    offered: enabled
    chosen: item?.referenceTemplateId ?? ""
    noneText: "Same as the verse"
    canChoose: item !== null
    // Scripture templates with a reference region. The list also has the template already chosen, checked,
    // even if it can't draw the reference now. The operator can then see which one is chosen.
    entries: TemplateLibrary.scriptureEntries.filter(t => t.hasReference)
    allTemplates: TemplateLibrary.entries.concat(TemplateLibrary.scriptureEntries)
    onChose: templateId => ServiceList.setReadingReferenceTemplate(serviceId, item.id, templateId)
}
