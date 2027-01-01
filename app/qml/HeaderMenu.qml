pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The menu of a service header (#412), from its settings button in Show and from a right-click. It holds the colors
// from Theme.headerColors, Rename and Remove.
ServiceMenu {
    id: headerMenu
    objectName: "headerMenu"
    minimumWidth: 200
    forItem: true

    required property ItemActions actions

    readonly property string itemColor: item?.color ?? ""

    VMenu {
        id: colorMenu
        objectName: "headerColorMenu"
        title: "Color"
        minimumWidth: 160

        VMenuItem {
            objectName: "headerColorNone"
            text: "None"
            inChoiceList: true
            chosen: headerMenu.itemColor === ""
            onTriggered: ServiceList.setHeaderColor(headerMenu.serviceId, headerMenu.itemId, "")
        }
        Instantiator {
            model: Theme.headerColors
            delegate: VMenuItem {
                required property var modelData
                objectName: "headerColor" + modelData.name
                text: modelData.name
                swatch: modelData.color
                inChoiceList: true
                chosen: headerMenu.itemColor !== "" && Qt.colorEqual(headerMenu.itemColor, modelData.color)
                onTriggered: ServiceList.setHeaderColor(headerMenu.serviceId, headerMenu.itemId,
                                                        modelData.color.toString())
            }
            onObjectAdded: (index, object) => colorMenu.insertItem(index + 1, object)
            onObjectRemoved: (index, object) => colorMenu.removeItem(object)
        }
    }
    VMenuItem {
        objectName: "headerRename"
        text: "Rename…"
        onTriggered: headerMenu.actions.renameHeader(headerMenu.serviceId, headerMenu.itemId, headerMenu.item?.title ?? "")
    }
    VMenuSeparator {}
    VMenuItem {
        objectName: "headerRemove"
        text: "Remove from service"
        onTriggered: ServiceList.removeItem(headerMenu.serviceId, headerMenu.itemId)
    }
}
