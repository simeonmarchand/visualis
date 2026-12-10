pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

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
    }
}
