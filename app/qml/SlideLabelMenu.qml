pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The choice of a slide's label (#405): None, the labels in the library's list, and Edit labels…. Show's
// and Edit's slide menus have it as a submenu, and the slide inspector's Label button opens it.
VMenu {
    id: labelMenu

    // The slides' label as {id, name}, or {} for none.
    property var chosen: ({})
    property bool mixed: false   // several slides with different labels, so none is checked
    readonly property string chosenId: chosen.id ?? ""
    // The chosen label if the list lacks it, so the operator sees what the slide has. It's listed last.
    readonly property var unlisted: !mixed && chosenId !== "" && SlideLabels.revision >= 0
                                    && SlideLabels.fields(chosenId).name === undefined ? [chosen] : []

    signal chose(var slideLabel)   // {id, name}, or {} for none
    signal editLabelsRequested()

    title: mixed ? "Label (mixed)" : "Label"
    minimumWidth: 180

    VMenuItem {
        objectName: "slideLabelNone"
        text: "None"
        inChoiceList: true
        chosen: !labelMenu.mixed && labelMenu.chosenId === ""
        onTriggered: labelMenu.chose({})
    }
    VMenuSeparator {}
    VMenuSeparator {
        visible: listed.count + labelMenu.unlisted.length > 0
        height: visible ? implicitHeight : 0
    }
    VMenuItem {
        objectName: "slideLabelEdit"
        text: "Edit labels…"
        onTriggered: labelMenu.editLabelsRequested()
    }

    Instantiator {
        id: listed
        model: SlideLabels
        delegate: VMenuItem {
            required property string labelId
            required property string name
            required property string color
            objectName: "slideLabel_" + labelId
            text: name
            swatch: color !== "" ? color : "transparent"
            inChoiceList: true
            chosen: !labelMenu.mixed && labelMenu.chosenId === labelId
            onTriggered: labelMenu.chose({ id: labelId, name: name })
        }
        onObjectAdded: (index, object) => labelMenu.insertItem(index + 2, object)
        onObjectRemoved: (index, object) => labelMenu.removeItem(object)
    }
    Instantiator {
        model: labelMenu.unlisted
        delegate: VMenuItem {
            required property var modelData
            objectName: "slideLabel_" + modelData.id
            text: modelData.name
            inChoiceList: true
            chosen: true
            onTriggered: labelMenu.chose(modelData)
        }
        onObjectAdded: (index, object) => labelMenu.insertItem(listed.count + 2 + index, object)
        onObjectRemoved: (index, object) => labelMenu.removeItem(object)
    }
}
