pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Marks a slide that runs a macro when it's taken live (#604). A tooltip names the macro. Like CutTextBadge, it
// creates no items for a slide with no macro, takes no clicks, and goes above the slide's MouseArea.
Loader {
    id: badge

    property bool filled: true   // for a badge over a slide's picture
    property var macro: ({})   // {id, name} as ServiceList.slidesFor gives it, or {} for none
    readonly property string macroId: macro.id ?? ""
    // The macro's current name, or "" if the macro is no longer in the library. The slide stores the name that the
    // macro had when it was chosen.
    readonly property string nameNow: macroId !== "" && CommandItems.revision >= 0 ? CommandItems.itemName("macro", macroId) : ""
    readonly property string message: macroId === "" ? "" : "Macro: " + (nameNow || macro.name + " (missing)")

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
