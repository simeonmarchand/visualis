pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Marks a slide that runs a macro when it's taken live (#604). A tooltip names the macro. Like CutTextBadge, it
// builds nothing for a slide with no macro, takes no clicks, and goes above the slide's MouseArea.
Loader {
    id: badge

    property bool filled: true   // for a badge over a slide's picture
    property var macro: ({})   // {id, name} as ServiceList.slidesFor gives it, or {} for none
    readonly property string macroId: macro.id ?? ""
    readonly property string message: macroId === "" ? "" : "Macro: " + shownName(macro, CommandItems.revision)

    // The name of `macro` in the library now. If the library has no such macro, it's the name the slide stored,
    // marked as missing. Pass CommandItems.revision, so a binding updates when the list changes.
    function shownName(macro: var, revision: int): string {
        return CommandItems.itemName("macro", macro.id) || macro.name + " (missing)"
    }

    active: macroId !== ""

    sourceComponent: VBadge {
        implicitHeight: 18
        filled: badge.filled
        iconName: "zap"
        Accessible.role: Accessible.StaticText
        Accessible.name: badge.message

        HoverHandler { id: hover }
        VTooltip {
            objectName: "slideMacroToolTip"
            visible: hover.hovered
            text: badge.message
        }
    }
}
