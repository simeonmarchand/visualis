pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// One service item's header in Show mode's whole-service grid (#156): collapse, title, slide
// count, LIVE when it's on screen, and Edit… for a song.
Item {
    id: header

    // ServiceGridModel's roles for a header row.
    required property int itemIndex
    required property var item
    required property bool collapsed
    required property int slideCount
    property bool live: false

    signal editRequested(string songId)

    readonly property string itemId: item.id ?? ""
    readonly property string songId: item.songId ?? ""
    readonly property bool isHeader: item.kind === "header"

    implicitHeight: 36

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.xs
        anchors.rightMargin: Theme.md
        spacing: Theme.sm

        VIconButton {
            objectName: "gridCollapse" + header.itemIndex
            Layout.preferredWidth: 24
            Layout.preferredHeight: 24
            iconSize: 14
            iconName: header.collapsed ? "chevron-right" : "chevron-down"
            tooltipText: header.collapsed ? "Show its slides" : "Hide its slides"
            focusPolicy: Qt.NoFocus
            visible: header.slideCount > 0
            onClicked: ServiceList.setCollapsed(header.itemId, !header.collapsed)
        }

        Text {
            Layout.fillWidth: true
            Layout.leftMargin: header.slideCount > 0 ? 0 : 24 + Theme.sm
            text: header.item.title ?? ""
            font: header.isHeader ? Theme.fontSection : Theme.fontBodyMedium
            color: header.isHeader ? Theme.textSecondary : Theme.textPrimary
            elide: Text.ElideRight
        }

        VBadge {
            visible: header.live
            tone: "live"
            filled: true
            text: "LIVE"
        }

        Text {
            visible: header.slideCount > 0
            text: header.slideCount === 1 ? "1 slide" : header.slideCount + " slides"
            font: Theme.fontCaption
            color: Theme.textTertiary
        }

        VButton {
            objectName: "gridEdit" + header.itemIndex
            visible: header.songId !== ""
            text: "Edit…"
            variant: "ghost"
            compact: true
            iconName: "edit"
            focusPolicy: Qt.NoFocus
            onClicked: header.editRequested(header.songId)
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.borderSubtle
    }
}
