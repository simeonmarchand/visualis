pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The pre-service check (#354). It lists every line PreserviceCheck has, under its area's
// heading. The lines update while the dialog is open, so plugging in a display or a MIDI
// interface clears its line.
VDialog {
    id: dialog
    objectName: "preserviceDialog"
    title: "Pre-service check"
    iconName: "check"
    preferredWidth: 560
    squeezedHeight: 280

    signal displaySettingsRequested()
    signal planUpdateRequested()   // the open service's Update from Planning Center… (#546)

    // Opens the dialog and checks the open service's media again.
    function check() {
        PreserviceCheck.runOnOpen()
        open()
    }

    function statusColor(status) {
        switch (status) {
        case "problem": return Theme.danger
        case "warning": return Theme.warning
        case "ok": return Theme.success
        }
        return Theme.textTertiary
    }

    contentItem: ColumnLayout {
        spacing: Theme.md

        Label {
            objectName: "preserviceSummary"
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font: Theme.fontBody
            color: Theme.textPrimary
            text: PreserviceCheck.summary
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 80
            Layout.preferredHeight: Math.min(linesList.contentHeight + Theme.sm, 420)
            radius: Theme.radiusMd
            color: Theme.bgPanel
            border.width: 1
            border.color: Theme.borderSubtle

            ListView {
                id: linesList
                objectName: "preserviceLines"
                anchors.fill: parent
                anchors.margins: Theme.xs
                clip: true
                model: PreserviceCheck.lines

                delegate: ColumnLayout {
                    id: row
                    required property var modelData
                    required property int index
                    width: ListView.view ? ListView.view.width : 0
                    spacing: 0

                    Label {
                        visible: row.modelData.heading !== ""
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.sm + 2
                        Layout.topMargin: row.index === 0 ? Theme.xs : Theme.md
                        font: Theme.fontBodyMedium
                        color: Theme.textSecondary
                        text: row.modelData.heading
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.sm + 2
                        Layout.rightMargin: Theme.sm + 2
                        Layout.topMargin: Theme.xs
                        Layout.bottomMargin: Theme.xs
                        spacing: Theme.sm

                        Rectangle {
                            Layout.preferredWidth: 6
                            Layout.preferredHeight: 6
                            Layout.alignment: Qt.AlignVCenter
                            radius: Theme.radiusPill
                            color: dialog.statusColor(row.modelData.status)
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font: Theme.fontBody
                            text: row.modelData.text
                            color: row.modelData.status === "skipped" || row.modelData.status === "checking"
                                   ? Theme.textSecondary : Theme.textPrimary
                        }

                        VButton {
                            objectName: "preserviceUpdateFromPlan"
                            visible: row.modelData.action === "updateFromPlan"
                            enabled: !PlanImporter.busy   // as the service menu's Update from Planning Center…
                            Layout.alignment: Qt.AlignVCenter
                            text: "Update from Planning Center…"
                            variant: "secondary"
                            compact: true
                            onClicked: dialog.planUpdateRequested()
                        }
                    }
                }

                ScrollBar.vertical: VScrollBar {}
            }
        }
    }

    footer: VDialogFooter {
        VButton {
            objectName: "preserviceDisplays"
            text: "Displays…"
            variant: "secondary"
            onClicked: dialog.displaySettingsRequested()
        }

        VButton {
            objectName: "preserviceCheckAgain"
            text: "Check Again"
            iconName: "refresh-cw"
            variant: "secondary"
            onClicked: PreserviceCheck.run()
        }

        Item { Layout.fillWidth: true }

        VButton {
            text: "Close"
            variant: "primary"
            onClicked: dialog.reject()
        }
    }
}
