pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// What a re-import would change (#56), shown before anything is saved: Apply or Cancel.
// The operator's own edits are always kept; the list says where Planning Center differs.
Dialog {
    id: dialog
    objectName: "reimportDialog"
    title: "Update from Planning Center"
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(580, parent.width - 48) : 580
    padding: 20

    readonly property bool ready: PlanImporter.reimportServiceId !== ""
    readonly property bool upToDate: ready && PlanImporter.reimportChanges.length === 0 && !PlanImporter.reimportNeedsSave
    onRejected: PlanImporter.cancelReimport()   // Cancel, Escape, or a click outside
    onAccepted: PlanImporter.applyReimport()

    function line(c) {
        switch (c.kind) {
        case "added": return (c.pcoItemId !== "" ? "Adding back: " : "Added: ") + c.title
        case "removed": return "Removed in Planning Center: " + c.title + " (kept here, marked removed)"
        case "restored": return "Back in the plan: " + c.title
        case "moved": return "Moved: " + c.title
        case "changed":
        case "keptEdit": return c.title + ": " + c.field + " " + c.detail
        case "keptPosition": return c.title + ": kept where you put it; Planning Center moved it"
        case "relink": return c.title + ": Planning Center has another song here, so it needs a song again"
        case "changedButDeleted":
        case "linked": return c.title + ": " + c.detail
        case "unreadable": return c.title !== "" ? c.title + ": " + c.detail : c.detail.charAt(0).toUpperCase() + c.detail.slice(1)
        }
        return c.title
    }

    function kindColor(kind: string): color {
        switch (kind) {
        case "added":
        case "restored":
            return Theme.success
        case "removed":
        case "relink":
        case "unreadable":
            return Theme.cued
        case "keptEdit":
        case "keptPosition":
            return Theme.textTertiary
        default:
            return Theme.accent
        }
    }

    function toggleAddBack(pcoItemId, on) {
        const ids = []
        for (const c of PlanImporter.reimportChanges) {
            if (c.kind === "added" && c.pcoItemId !== "" && c.pcoItemId !== pcoItemId)
                ids.push(c.pcoItemId)
        }
        if (on)
            ids.push(pcoItemId)
        PlanImporter.setReimportAddBack(ids)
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
                name: "refresh-cw"
                size: 18
                color: Theme.accent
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

    contentItem: ColumnLayout {
        spacing: Theme.md

        // The service changed while this was open: a new diff to look at before applying.
        Rectangle {
            Layout.fillWidth: true
            visible: dialog.ready && PlanImporter.reimportNotice !== ""
            radius: Theme.radiusMd
            color: Theme.cuedMuted
            border.width: 1
            border.color: Qt.rgba(Theme.cued.r, Theme.cued.g, Theme.cued.b, 0.4)
            implicitHeight: noticeRow.implicitHeight + Theme.md * 2

            RowLayout {
                id: noticeRow
                anchors {
                    left: parent.left
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                    leftMargin: Theme.md
                    rightMargin: Theme.md
                }
                spacing: Theme.sm

                VIcon {
                    name: "alert-triangle"
                    size: 16
                    color: Theme.cued
                    Layout.alignment: Qt.AlignTop
                    Layout.topMargin: 1
                }

                Label {
                    objectName: "reimportNotice"
                    Layout.fillWidth: true
                    visible: dialog.ready && PlanImporter.reimportNotice !== ""
                    wrapMode: Text.Wrap
                    font: Theme.fontBodyMedium
                    color: Theme.textPrimary
                    text: PlanImporter.reimportNotice
                }
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            font: Theme.fontBody
            color: Theme.textPrimary
            text: dialog.ready ? PlanImporter.reimportSummary : PlanImporter.status
        }

        Rectangle {
            Layout.fillWidth: true
            visible: dialog.ready && PlanImporter.reimportChanges.length > 0
            Layout.preferredHeight: Math.min(changesList.contentHeight + Theme.sm, 328)
            radius: Theme.radiusMd
            color: Theme.bgSurface
            border.width: 1
            border.color: Theme.borderSubtle

            ListView {
                id: changesList
                objectName: "reimportChanges"
                anchors.fill: parent
                anchors.margins: Theme.xs
                clip: true
                visible: dialog.ready && PlanImporter.reimportChanges.length > 0
                model: PlanImporter.reimportChanges

                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: ListView.view ? ListView.view.width : 0
                    implicitHeight: rowLayout.implicitHeight + Theme.sm * 2

                    RowLayout {
                        id: rowLayout
                        anchors {
                            left: parent.left
                            right: parent.right
                            verticalCenter: parent.verticalCenter
                            leftMargin: Theme.sm + 2
                            rightMargin: Theme.sm + 2
                        }
                        spacing: Theme.sm

                        Rectangle {
                            Layout.preferredWidth: 6
                            Layout.preferredHeight: 6
                            Layout.alignment: Qt.AlignVCenter
                            radius: Theme.radiusPill
                            color: dialog.kindColor(row.modelData.kind)
                        }

                        Label {
                            Layout.fillWidth: true
                            wrapMode: Text.Wrap
                            font: Theme.fontBody
                            text: dialog.line(row.modelData)
                            color: row.modelData.kind === "keptEdit" || row.modelData.kind === "keptPosition"
                                   ? Theme.textSecondary : Theme.textPrimary
                        }

                        // Ticking it works the diff out again, so what's shown is what Apply does.
                        CheckBox {
                            id: addBackBox
                            objectName: "addBack" + row.index
                            visible: row.modelData.pcoItemId !== ""
                            checked: row.modelData.kind === "added"
                            hoverEnabled: true
                            text: "Add back"
                            font: Theme.fontBody
                            spacing: Theme.sm
                            padding: 0
                            onToggled: dialog.toggleAddBack(row.modelData.pcoItemId, checked)

                            indicator: Rectangle {
                                implicitWidth: 16
                                implicitHeight: 16
                                x: addBackBox.leftPadding
                                y: (addBackBox.height - height) / 2
                                radius: 4
                                color: addBackBox.checked ? Theme.accent : Theme.bgPanel
                                border.width: 1
                                border.color: addBackBox.checked
                                              ? Theme.accent
                                              : (addBackBox.hovered ? Theme.borderStrong : Theme.borderDefault)

                                VIcon {
                                    anchors.centerIn: parent
                                    visible: addBackBox.checked
                                    name: "check"
                                    size: 11
                                    color: Theme.textOnAccent
                                }
                            }

                            contentItem: Text {
                                text: addBackBox.text
                                font: addBackBox.font
                                color: Theme.textPrimary
                                verticalAlignment: Text.AlignVCenter
                                leftPadding: addBackBox.indicator.width + addBackBox.spacing
                            }
                        }
                    }

                    Rectangle {
                        visible: row.index < changesList.count - 1
                        anchors {
                            left: parent.left
                            right: parent.right
                            bottom: parent.bottom
                            leftMargin: Theme.sm
                            rightMargin: Theme.sm
                        }
                        height: 1
                        color: Theme.borderSubtle
                    }
                }

                ScrollBar.vertical: VScrollBar {}
            }
        }

        // Partly read: what Planning Center sent that couldn't be used.
        Rectangle {
            Layout.fillWidth: true
            visible: dialog.ready && PlanImporter.reimportNotes.length > 0
            radius: Theme.radiusSm
            color: Theme.bgPanel
            border.width: 1
            border.color: Theme.borderSubtle
            implicitHeight: notesLabel.implicitHeight + Theme.sm * 2

            Label {
                id: notesLabel
                objectName: "reimportNotes"
                anchors {
                    left: parent.left
                    right: parent.right
                    verticalCenter: parent.verticalCenter
                    leftMargin: Theme.md
                    rightMargin: Theme.md
                }
                visible: dialog.ready && PlanImporter.reimportNotes.length > 0
                wrapMode: Text.Wrap
                font: Theme.fontCaption
                color: Theme.textSecondary
                text: PlanImporter.reimportNotes.join("\n")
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
                text: dialog.upToDate ? "Close" : "Cancel"
                variant: "secondary"
                onClicked: dialog.reject()
            }

            Item { Layout.fillWidth: true }

            VButton {
                objectName: "applyReimport"
                text: "Apply"
                iconName: "check"
                variant: "primary"
                enabled: dialog.ready && !dialog.upToDate && !PlanImporter.busy
                onClicked: dialog.accept()
            }
        }
    }
}
