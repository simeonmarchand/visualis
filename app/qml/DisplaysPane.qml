pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Settings → Displays (#261): the display each output is on, its status, and the stage
// template. Set up once per room; the operator window's banners say when a display needs
// a look, and the identical-displays one opens this tab.
ScrollView {
    id: pane
    objectName: "displaysPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    ColumnLayout {
        width: pane.availableWidth
        spacing: Theme.md

        VSectionHeader {
            Layout.fillWidth: true
            title: "Outputs"
        }

        // The banners' warnings again, next to the choices that fix them: Settings may cover
        // the operator window's banners.
        Rectangle {
            objectName: "displaysPaneIdentical"
            Layout.fillWidth: true
            visible: OutputController.identicalDisplays.length > 0
            implicitHeight: identicalCol.implicitHeight + Theme.sm * 2
            radius: Theme.radiusSm
            color: Theme.cuedMuted
            border.width: 1
            border.color: Qt.rgba(Theme.cued.r, Theme.cued.g, Theme.cued.b, 0.4)

            ColumnLayout {
                id: identicalCol
                anchors.fill: parent
                anchors.margins: Theme.sm
                spacing: Theme.xs + 2

                Label {
                    Layout.fillWidth: true
                    text: "Identical displays (" + OutputController.identicalDisplays.join(", ")
                          + ") are told apart by position. Check each output is on the right one."
                    font: Theme.fontCaption
                    color: Theme.cued
                    wrapMode: Text.WordWrap
                }
                VButton {
                    text: "They're right"
                    variant: "secondary"
                    compact: true
                    focusPolicy: Qt.NoFocus
                    onClicked: OutputController.confirmIdenticalDisplays()
                }
            }
        }

        Label {
            objectName: "displaysPaneSettling"
            Layout.fillWidth: true
            visible: OutputController.settling
            text: "Displays are reconnecting…"
            font: Theme.fontCaption
            color: Theme.cued
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: [{ role: "audience", title: "Audience" }, { role: "stage", title: "Stage" }]

            delegate: ColumnLayout {
                id: roleBlock
                required property var modelData
                required property int index
                readonly property bool isAssigned: (OutputController.assignments[roleBlock.modelData.role] ?? "") !== ""
                Layout.fillWidth: true
                spacing: Theme.xs

                Rectangle {
                    visible: roleBlock.index > 0
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.xs
                    Layout.bottomMargin: Theme.xs
                    Layout.preferredHeight: 1
                    color: Theme.borderSubtle
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Theme.xs + 2

                    Rectangle {
                        Layout.preferredWidth: 6
                        Layout.preferredHeight: 6
                        radius: Theme.radiusPill
                        color: roleBlock.isAssigned ? Theme.success : Theme.textTertiary
                        Layout.alignment: Qt.AlignVCenter
                    }

                    Label {
                        text: roleBlock.modelData.title
                        font: Theme.fontBodyMedium
                        color: Theme.textPrimary
                    }

                    Label {
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignRight
                        text: OutputController.status[roleBlock.modelData.role] ?? ""
                        font: Theme.fontCaption
                        color: Theme.textSecondary
                        elide: Text.ElideRight
                    }
                }

                VComboBox {
                    id: choice
                    objectName: roleBlock.modelData.role + "DisplayChoice"
                    Layout.fillWidth: true
                    focusPolicy: Qt.NoFocus
                    model: OutputController.displays
                    textRole: "label"
                    valueRole: "ref"
                    currentIndex: assignedIndex()
                    displayText: currentIndex < 0 ? "Choose a display" : currentText
                    function assignedIndex(): int {
                        return count > 0 ? indexOfValue(OutputController.assignments[roleBlock.modelData.role] ?? "") : -1
                    }
                    onActivated: {
                        OutputController.assign(roleBlock.modelData.role, currentValue)
                        // Picking breaks the binding; restore it so the other role's picker
                        // and replugs keep this one showing the real assignment.
                        currentIndex = Qt.binding(choice.assignedIndex)
                    }
                }

                // The stage's template (#140): it shows what's drawn, and why when that isn't the choice.
                Loader {
                    active: roleBlock.modelData.role === "stage"
                    visible: active
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.xs
                    sourceComponent: ColumnLayout {
                        spacing: Theme.xs

                        Label {
                            text: "Stage template"
                            font: Theme.fontCaption
                            color: Theme.textSecondary
                        }

                        VComboBox {
                            id: stageTemplate
                            objectName: "stageTemplateChoice"
                            Layout.fillWidth: true
                            focusPolicy: Qt.NoFocus
                            model: TemplateLibrary.stageEntries
                            textRole: "name"
                            valueRole: "id"
                            currentIndex: drawnIndex()
                            // Reads count so it runs again once the model is in.
                            function drawnIndex(): int { return count > 0 ? indexOfValue(StageLayout.drawnId) : -1 }
                            onActivated: {
                                StageLayout.choose(currentValue)
                                currentIndex = Qt.binding(stageTemplate.drawnIndex)
                            }
                        }

                        Label {
                            objectName: "stageTemplateProblem"
                            Layout.fillWidth: true
                            visible: text !== ""
                            text: StageLayout.problem
                            color: Theme.cued
                            font: Theme.fontCaption
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }
        }
    }
}
