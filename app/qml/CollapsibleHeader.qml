pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A section header that expands or collapses its section. The Text tab uses it for Outline and
// Shadow. The Box tab uses it for Fill, Stroke and Shadow. Theme mode's list uses it for each kind
// of template (#554). It marks a section that has an override. Buttons in `actions` work while the
// section is collapsed.
Rectangle {
    id: hdr
    required property string title
    required property bool expanded
    property string iconName: ""
    property bool hasOverride: false
    property alias actions: actionsRow.data
    signal toggled()

    Layout.fillWidth: true
    Layout.topMargin: Theme.xs
    implicitHeight: 28
    radius: Theme.radiusSm
    color: hdrHover.hovered ? Theme.bgSurfaceHover : Theme.bgSurface

    // This is under the row, so the buttons in the row get their own clicks.
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: hdr.toggled()
    }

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
        VIcon {
            visible: hdr.iconName !== ""
            name: hdr.iconName
            size: 14
            color: Theme.textTertiary
        }
        Label {
            Layout.fillWidth: true
            text: hdr.title
            elide: Text.ElideRight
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
        Item {
            visible: actionsRow.children.length > 0
            implicitWidth: actionsRow.implicitWidth
            Layout.fillHeight: true

            // This keeps a click on a disabled button from reaching the header.
            MouseArea { anchors.fill: parent }
            RowLayout {
                id: actionsRow
                anchors.fill: parent
                spacing: 0
            }
        }
    }

    HoverHandler { id: hdrHover }
}
