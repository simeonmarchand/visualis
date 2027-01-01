pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// Apple-style inspector row: left label with overridden/mixed indicators, right control slot,
// and an optional reset button (spec §5).
RowLayout {
    id: root

    property string label: ""
    property real labelWidth: 92
    property bool overridden: false
    property bool mixed: false
    property bool showReset: overridden
    property string resetObjectName: ""
    property string resetTooltip: "Reset to template"
    property string resetMenuText: "Reset to Template"   // the same in the right-click menu
    default property alias control: controlSlot.data

    signal resetRequested()

    spacing: Theme.sm
    implicitHeight: Math.max(28, controlSlot.implicitHeight)

    Text {
        visible: root.label !== "" || root.labelWidth > 0
        text: root.label + (root.mixed ? " (mixed)" : "")
        font.pixelSize: Theme.fontSizeBody
        font.weight: root.overridden ? Font.Medium : Font.Normal
        font.italic: root.mixed
        color: root.overridden ? Theme.warning : Theme.textSecondary
        elide: Text.ElideRight
        Layout.preferredWidth: root.mixed ? Math.max(root.labelWidth, implicitWidth) : root.labelWidth
        Layout.alignment: Qt.AlignVCenter
    }

    RowLayout {
        id: controlSlot
        spacing: Theme.xs + 2
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignVCenter
    }

    VIconButton {
        objectName: root.resetObjectName
        visible: root.showReset
        iconName: "rotate-ccw"
        iconSize: 13
        compact: true
        tooltipText: root.resetTooltip
        Layout.alignment: Qt.AlignVCenter
        onClicked: root.resetRequested()

        // The row's right-click menu (#571). It is in the button because the row would lay out its own child as a
        // control, and because the row has the menu only while it has the button.
        MenuTarget {
            x: -parent.x
            y: -parent.y
            width: root.width
            height: root.height
            covers: root
            key: "inspectorRow:" + root.resetObjectName
            menuFor: () => {
                rowMenu.active = true
                return rowMenu.item
            }
        }
        Loader {
            id: rowMenu
            active: false   // until the first right-click, because the inspectors have dozens of rows
            sourceComponent: VMenu {
                objectName: "inspectorRowMenu"
                VMenuItem {
                    objectName: "resetRowItem"
                    text: root.resetMenuText
                    onTriggered: root.resetRequested()
                }
            }
        }
    }
}
