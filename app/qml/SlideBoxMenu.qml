import QtQuick
import Visualis.Ui

// The right-click menu of a box in Edit (#571), on the canvas and in the Objects list. The box needn't be the selected
// one, so each item selects the box before it acts. Like the Box and Text tabs, the menu changes every selected slide.
VMenu {
    id: root

    required property SlideSession session
    property string boxId: ""
    property var resets: ({})   // SlideSession.boxResets

    signal boxPicked(string boxId)   // comes before the item's action
    signal textEditRequested()

    readonly property bool takesText: boxId === "main" || session.regions.some(r => r.id === boxId && r.takesSlideText)

    function forBox(id: string): VMenu {
        boxId = id
        resets = session.boxResets(id)
        return root
    }

    // The session refuses a box that the slide's own template lacks (#531). The action would then change the box that
    // stays selected, which can be live.
    function act(action: var) {
        root.boxPicked(root.boxId)
        if (root.session.regionId === root.boxId)
            action()
    }

    VMenuItem {
        objectName: "editBoxText"
        text: "Edit Text"
        offered: root.takesText
        onTriggered: root.act(() => root.textEditRequested())
    }
    AlignMenu {
        objectName: "slideBoxAlignMenu"
        onChosen: edge => root.act(() => root.session.alignSelectedFrame(edge))
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "copyBoxStyle"
        text: "Copy Text Style"
        onTriggered: root.act(() => root.session.copySlideStyle())
    }
    VMenuItem {
        objectName: "pasteBoxStyle"
        text: "Paste Text Style"
        enabled: root.session.hasCopiedStyle
        onTriggered: root.act(() => root.session.pasteSlideStyle())
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "resetBox"
        text: "Reset Box"
        enabled: root.resets.box ?? false
        onTriggered: root.act(() => root.session.resetSlideFrame())
    }
    VMenuItem {
        objectName: "useTemplateBoxText"
        text: "Use Template's Text"
        offered: root.resets.text ?? false
        onTriggered: root.act(() => root.session.resetSlideRegionText())
    }
}
