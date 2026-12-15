pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A section header in the style panels that folds its section open or shut: Outline and Shadow in
// the Text tab, Fill, Stroke and Shadow in the Box tab. It marks a section with an override.
Rectangle {
    id: hdr
    required property string title
    required property bool expanded
    property bool hasOverride: false
    signal toggled()

    Layout.fillWidth: true
    Layout.topMargin: Theme.xs
    implicitHeight: 28
    radius: Theme.radiusSm
    color: hdrHover.hovered ? Theme.bgSurfaceHover : Theme.bgSurface

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.sm
        anchors.rightMargin: Theme.sm
        spacing: Theme.xs

        VIcon {
            name: hdr.expanded ? "chevron-down" : "chevron-right"
            size: 12
            color: Theme.textSecondary
        }
        Label {
            Layout.fillWidth: true
            text: hdr.title
            font: Theme.fontBodyMedium
            color: hdr.hasOverride ? Theme.warning : Theme.textPrimary
        }
        Rectangle {
            visible: hdr.hasOverride
            Layout.preferredWidth: 6
            Layout.preferredHeight: 6
            radius: Theme.radiusPill
            color: Theme.warning
        }
    }

    HoverHandler { id: hdrHover }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: hdr.toggled()
    }
}
