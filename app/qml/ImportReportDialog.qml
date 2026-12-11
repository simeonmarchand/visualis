pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The library's full import report, scrollable: the pane shows only a summary (#80).
VDialog {
    id: dialog
    title: "Import report"
    iconName: "alert-circle"
    iconColor: Theme.warning
    preferredWidth: 640
    height: parent ? Math.min(520, parent.height - 48) : 520

    property string report: SongLibrary.report
    property bool copied: false

    onClosed: copied = false

    Timer {
        id: copiedReset
        interval: 1500
        onTriggered: dialog.copied = false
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

    footer: VDialogFooter {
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
