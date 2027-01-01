pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The Box tab's six align buttons as a submenu, for a box's right-click menu (#571).
VMenu {
    id: root
    title: "Align"
    minimumWidth: 150

    signal chosen(string edge)   // a name that frameAlignFromName accepts

    component Edge: VMenuItem {
        required property string edge
        objectName: "alignMenu_" + edge
        onTriggered: root.chosen(edge)
    }

    Edge { edge: "left"; text: "Left" }
    Edge { edge: "centerH"; text: "Center" }
    Edge { edge: "right"; text: "Right" }
    VMenuSeparator {}
    Edge { edge: "top"; text: "Top" }
    Edge { edge: "centerV"; text: "Middle" }
    Edge { edge: "bottom"; text: "Bottom" }
}
