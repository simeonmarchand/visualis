pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The library's full import report, scrollable: the pane shows only a summary (#80).
Dialog {
    id: dialog
    title: "Import report"
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(640, parent.width - 48) : 640
    height: parent ? Math.min(520, parent.height - 48) : 520
    padding: 20

    property string report: SongLibrary.report
    property bool copied: false

    onClosed: copied = false

    Timer {
        id: copiedReset
        interval: 1500
        onTriggered: dialog.copied = false
    }

    Overlay.modal: Rectangle {
        color: Qt.rgba(Theme.canvasBlack.r, Theme.canvasBlack.g, Theme.canvasBlack.b, 0.55)
    }

    background: Rectangle {
        radius: Theme.radiusLg
        color: Theme.bgElevated
        border.width: 1
        border.color: Theme.borderDefault

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                leftMargin: 1
                rightMargin: 1
                topMargin: 1
            }
            height: 1
            radius: Theme.radiusLg
            color: Theme.innerHighlight
        }
    }

    header: Item {
        implicitHeight: headerRow.implicitHeight + Theme.lg * 2

        RowLayout {
            id: headerRow
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: 20
                rightMargin: 16
            }
            spacing: Theme.sm + 2

            VIcon {
                name: "alert-circle"
                size: 18
                color: Theme.cued
                Layout.alignment: Qt.AlignVCenter
            }

            Label {
                text: dialog.title
                font: Theme.fontTitle
                color: Theme.textPrimary
                elide: Text.ElideRight
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignVCenter
            }

            VIconButton {
                iconName: "x"
                iconSize: 15
                tooltipText: "Close"
                shortcutText: "Esc"
                Layout.alignment: Qt.AlignVCenter
                onClicked: dialog.reject()
            }
        }

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                leftMargin: 1
                rightMargin: 1
            }
            height: 1
            color: Theme.borderSubtle
        }
    }

    contentItem: Rectangle {
        radius: Theme.radiusMd
        color: Theme.bgSurface
        border.width: 1
        border.color: Theme.borderSubtle

        ScrollView {
            anchors.fill: parent
            anchors.margins: 1
            clip: true
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical: VScrollBar {}

            TextArea {
                id: reportArea
                objectName: "libraryReportText"
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                font: Theme.fontMono
                color: Theme.textPrimary
                selectionColor: Theme.accentMuted
                selectedTextColor: Theme.textPrimary
                padding: Theme.md
                text: dialog.report
                background: Item {}
            }
        }
    }

    footer: Item {
        implicitHeight: footerRow.implicitHeight + Theme.lg * 2

        Rectangle {
            anchors {
                left: parent.left
                right: parent.right
                top: parent.top
                leftMargin: 1
                rightMargin: 1
            }
            height: 1
            color: Theme.borderSubtle
        }

        RowLayout {
            id: footerRow
            anchors {
                left: parent.left
                right: parent.right
                verticalCenter: parent.verticalCenter
                leftMargin: 20
                rightMargin: 20
            }
            spacing: Theme.sm

            VButton {
                text: dialog.copied ? "Copied" : "Copy Report"
                iconName: dialog.copied ? "check" : "copy"
                variant: "secondary"
                enabled: dialog.report !== ""
                onClicked: {
                    reportArea.selectAll()
                    reportArea.copy()
                    reportArea.deselect()
                    dialog.copied = true
                    copiedReset.restart()
                }
            }

            Item { Layout.fillWidth: true }

            VButton {
                text: "Close"
                variant: "primary"
                onClicked: dialog.reject()
            }
        }
    }
}
