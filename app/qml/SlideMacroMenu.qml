import QtQuick
import Visualis.Ui

// Show's submenu for the macro that slides of a service item run when they're taken live (#604). It lists None and
// the saved macros.
ChoiceMenu {
    id: macroMenu

    // The slides, from ShowView.itemSlides(), or null for slides that aren't in a service.
    property var target: null
    readonly property var macro: target?.macro ?? ({})   // {id, name}, or {} for none

    title: mixed ? "Run Macro (mixed)" : "Run Macro"
    minimumWidth: 180
    offered: target !== null
    chosen: macro.id ?? ""
    mixed: target?.macroMixed === true
    noneText: "None"
    noneObjectName: "slideMacroNone"
    entryObjectNamePrefix: "slideMacro_"
    entries: CommandItems.revision >= 0 ? CommandItems.items("macro") : []
    unlistedEntry: ({ id: macro.id ?? "", name: (macro.name ?? "") + " (missing)" })
    onPicked: entry => {
        if (mixed || entry.id !== chosen)   // the missing one's name here isn't the name the slide stored
            ServiceList.setSlideMacro(target.serviceId, target.item.id, target.keys, entry.id, entry.name)
    }
}
