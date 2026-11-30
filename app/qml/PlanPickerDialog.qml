pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Pick a Planning Center plan and import it into a new service (#54). Upcoming plans come
// first. Nothing here waits on the network: lists fill in when Planning Center answers.
Dialog {
    id: dialog
    objectName: "planPickerDialog"
    title: "Import a plan from Planning Center"
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(580, parent.width - 48) : 580
    height: parent ? Math.min(implicitHeight, Math.max(320, parent.height - 48)) : implicitHeight
    padding: 20

    readonly property string serviceTypeId: types.currentIndex >= 0 && types.currentIndex < PlanImporter.serviceTypes.length
                                            ? PlanImporter.serviceTypes[types.currentIndex].id : ""
    readonly property var plan: plans.currentIndex >= 0 && plans.currentIndex < PlanImporter.plans.length
                                ? PlanImporter.plans[plans.currentIndex] : null

    onOpened: PlanImporter.loadServiceTypes()
    onServiceTypeIdChanged: if (serviceTypeId !== "") PlanImporter.loadPlans(serviceTypeId)

    Overlay.modal: Rectangle {
        color: Theme.scrim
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
                leftMargin: Theme.radiusLg
                rightMargin: Theme.radiusLg
                topMargin: 1
            }
            height: 1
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
                name: "cloud-download"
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

        ColumnLayout {
            Layout.fillWidth: true
            spacing: Theme.xs + 2

            Label {
                text: "Service Type"
                font: Theme.fontSection
                color: Theme.textTertiary
            }

            ComboBox {
                id: types
                objectName: "serviceTypes"
                Layout.fillWidth: true
                implicitHeight: 34
                hoverEnabled: true
                font: Theme.fontBody
                model: PlanImporter.serviceTypes
                textRole: "name"

                indicator: VIcon {
                    x: types.width - width - Theme.sm - 2
                    y: (types.height - height) / 2
                    name: "chevron-down"
                    size: 14
                    color: Theme.textSecondary
                }

                contentItem: Text {
                    leftPadding: Theme.md - 2
                    rightPadding: types.indicator.width + Theme.lg
                    text: types.displayText
                    font: types.font
                    color: types.count > 0 ? Theme.textPrimary : Theme.textTertiary
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }

                background: Rectangle {
                    radius: Theme.radiusSm
                    color: types.pressed
                           ? Theme.bgSurfacePressed
                           : (types.hovered ? Theme.bgSurfaceHover : Theme.bgSurface)
                    border.width: types.visualFocus || types.popup.visible ? 1.5 : 1
                    border.color: types.visualFocus || types.popup.visible
                                  ? Theme.accent
                                  : (types.hovered ? Theme.borderStrong : Theme.borderDefault)

                    Behavior on color {
                        ColorAnimation {
                            duration: Theme.durationFast
                            easing.type: Theme.easingType
                        }
                    }
                }

                delegate: ItemDelegate {
                    id: typeDelegate
                    required property var modelData
                    required property int index
                    width: types.popup.availableWidth
                    implicitHeight: 30
                    highlighted: types.highlightedIndex === index
                    hoverEnabled: true

                    contentItem: Text {
                        text: typeDelegate.modelData.name
                        font: typeDelegate.highlighted ? Theme.fontBodyMedium : Theme.fontBody
                        color: typeDelegate.highlighted ? Theme.textPrimary : Theme.textSecondary
                        elide: Text.ElideRight
                        verticalAlignment: Text.AlignVCenter
                    }

                    background: Rectangle {
                        radius: Theme.radiusSm
                        color: typeDelegate.highlighted
                               ? Theme.accentMuted
                               : (typeDelegate.hovered ? Theme.bgSurfaceHover : "transparent")
                    }
                }

                popup: Popup {
                    y: types.height + Theme.xs
                    width: types.width
                    padding: Theme.xs
                    implicitHeight: Math.min(contentItem.implicitHeight + padding * 2, 260)

                    contentItem: ListView {
                        clip: true
                        implicitHeight: contentHeight
                        model: types.popup.visible ? types.delegateModel : null
                        currentIndex: types.highlightedIndex
                        ScrollBar.vertical: VScrollBar {}
                    }

                    background: Rectangle {
                        radius: Theme.radiusMd
                        color: Theme.bgElevated
                        border.width: 1
                        border.color: Theme.borderDefault
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: Theme.xs + 2

            Label {
                text: "Plans"
                font: Theme.fontSection
                color: Theme.textTertiary
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 120
                Layout.preferredHeight: 248
                radius: Theme.radiusMd
                color: Theme.bgSurface
                border.width: 1
                border.color: Theme.borderSubtle

                ListView {
                    id: plans
                    objectName: "plans"
                    anchors.fill: parent
                    anchors.margins: Theme.xs
                    clip: true
                    spacing: 2
                    model: PlanImporter.plans
                    currentIndex: 0

                    delegate: ItemDelegate {
                        id: planRow
                        required property var modelData
                        required property int index
                        width: ListView.view ? ListView.view.width : 0
                        implicitHeight: 34
                        highlighted: ListView.isCurrentItem
                        hoverEnabled: true
                        leftPadding: Theme.sm + 2
                        rightPadding: Theme.sm + 2
                        onClicked: plans.currentIndex = index
                        onDoubleClicked: PlanImporter.importPlan(dialog.serviceTypeId, modelData.id)

                        contentItem: RowLayout {
                            spacing: Theme.sm

                            VIcon {
                                name: "list"
                                size: 14
                                color: planRow.highlighted ? Theme.accent : Theme.textTertiary
                                Layout.alignment: Qt.AlignVCenter
                            }

                            Text {
                                Layout.fillWidth: true
                                text: planRow.modelData.label
                                font: planRow.highlighted ? Theme.fontBodyMedium : Theme.fontBody
                                color: planRow.highlighted ? Theme.textPrimary : Theme.textSecondary
                                elide: Text.ElideRight
                                Layout.alignment: Qt.AlignVCenter
                            }

                            VBadge {
                                text: planRow.modelData.itemsCount + (planRow.modelData.itemsCount === 1 ? " item" : " items")
                                tone: planRow.highlighted ? "accent" : "neutral"
                                monospace: true
                                Layout.alignment: Qt.AlignVCenter
                            }
                        }

                        background: Rectangle {
                            radius: Theme.radiusSm
                            color: planRow.highlighted
                                   ? Theme.accentMuted
                                   : (planRow.hovered ? Theme.bgSurfaceHover : "transparent")
                            border.width: planRow.highlighted ? 1 : 0
                            border.color: planRow.highlighted
                                          ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.35)
                                          : "transparent"

                            Behavior on color {
                                ColorAnimation {
                                    duration: Theme.durationFast
                                    easing.type: Theme.easingType
                                }
                            }
                        }
                    }

                    ScrollBar.vertical: VScrollBar {}

                    Label {
                        anchors.centerIn: parent
                        width: parent.width - Theme.xl
                        visible: plans.count === 0
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        font: Theme.fontBody
                        color: Theme.textTertiary
                        text: PlanImporter.busy ? "Loading plans…" : "No plans available for this service type."
                    }
                }
            }
        }

        ScrollView {
            id: statusScroll
            Layout.fillWidth: true
            visible: PlanImporter.status !== ""
            Layout.preferredHeight: Math.min(statusLabel.implicitHeight, 84)
            Layout.maximumHeight: 84
            clip: true
            contentWidth: availableWidth
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
            ScrollBar.vertical: VScrollBar {}

            Label {
                id: statusLabel
                objectName: "planImportStatus"
                width: statusScroll.availableWidth
                visible: text !== ""
                text: PlanImporter.status
                font: Theme.fontCaption
                wrapMode: Text.WordWrap
                color: Theme.textSecondary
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
                text: "Close"
                variant: "secondary"
                onClicked: dialog.reject()
            }

            Item { Layout.fillWidth: true }

            VButton {
                text: "Open in Planning Center"
                iconName: "link"
                variant: "ghost"
                enabled: dialog.plan !== null && dialog.plan.url !== ""
                onClicked: Qt.openUrlExternally(dialog.plan.url)
            }

            VButton {
                objectName: "importPlan"
                text: "Import"
                iconName: "cloud-download"
                variant: "primary"
                enabled: !PlanImporter.busy && dialog.plan !== null
                onClicked: PlanImporter.importPlan(dialog.serviceTypeId, dialog.plan.id)
            }
        }
    }
}
