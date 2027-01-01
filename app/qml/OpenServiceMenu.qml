pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The submenu that opens a service, for a menu that shows while no service is open (#570).
VMenu {
    id: openMenu
    title: "Open service"
    readonly property bool hasServices: ServiceList.services.length > 0

    Instantiator {
        model: ServiceList.services
        delegate: VMenuItem {
            required property int index
            required property var modelData
            objectName: "openService" + index
            text: modelData.title
            onTriggered: ServiceList.openService(modelData.id)
        }
        onObjectAdded: (index, object) => openMenu.insertItem(index, object)
        onObjectRemoved: (index, object) => openMenu.removeItem(object)
    }
}
