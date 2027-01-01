pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The menu of what a new stage box can show (#397). The Objects list's + button opens it. It is also a submenu of the
// right-click menu of a stage template's canvas (#571).
VMenu {
    id: root
    title: "Add Box"
    minimumWidth: 180

    required property TemplateEditor editor
    signal chosen(string source)

    Repeater {
        model: root.editor.sources
        delegate: VMenuItem {
            required property var modelData
            objectName: "addStageBox_" + modelData.source
            text: modelData.name
            onTriggered: root.chosen(modelData.source)
        }
    }
}
