pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The Displays tab in Settings (#261). It shows the display each output is on, the output's
// status, the stage template, and how the livestream output looks (#386). The operator sets it up
// once per room. The operator window's banners say when a display needs checking, and both the
// banners and the toolbar's output pill open this tab.
ScrollView {
    id: pane
    objectName: "displaysPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    VColorDialog {
        id: keyColorDialog
        objectName: "livestreamKeyColorDialog"
        onAccepted: LivestreamLook.keyColor = selectedColor.toString()
    }

    ColumnLayout {
        width: pane.availableWidth
        spacing: Theme.md

        VSectionHeader {
            Layout.fillWidth: true
            title: "Outputs"
        }

        // The banners' warnings again, next to the choices that fix them: Settings may cover
        // the operator window's banners.
        VCallout {
            Layout.fillWidth: true
            visible: OutputController.identicalDisplays.length > 0
            compact: true
            icon: "alert-triangle"
            text: "Identical displays (" + OutputController.identicalDisplays.join(", ")
                  + ") are told apart by position. Check each output is on the right one."
            font: Theme.fontCaption

            VButton {
                text: "They're right"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: OutputController.confirmIdenticalDisplays()
            }
        }

        Label {
            Layout.fillWidth: true
            visible: OutputController.settling
            text: "Displays are reconnecting…"
            font: Theme.fontCaption
            color: Theme.warning
            wrapMode: Text.WordWrap
        }

        Repeater {
            model: OutputController.roles

            delegate: ColumnLayout {
                id: roleBlock
                required property var modelData
                required property int index
                readonly property bool isOnDisplay: OutputController.onDisplay.includes(roleBlock.modelData.role)
                readonly property bool isOff: OutputController.turnedOff.includes(roleBlock.modelData.role)
                // The livestream takes no free display, so it is used only once the operator
                // gives it a display. Its menu offers None for that reason.
                readonly property bool optional: !roleBlock.modelData.takesFreeDisplay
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
                        color: roleBlock.isOff ? Theme.warning : (roleBlock.isOnDisplay ? Theme.success : Theme.textTertiary)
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

                    VButton {
                        objectName: roleBlock.modelData.role + "OnOffButton"
                        text: roleBlock.isOff ? "Turn On" : "Turn Off"
                        variant: "secondary"
                        compact: true
                        focusPolicy: Qt.NoFocus
                        onClicked: OutputController.toggle(roleBlock.modelData.role)
                    }
                }

                Label {
                    objectName: roleBlock.modelData.role + "OffNote"
                    Layout.fillWidth: true
                    visible: roleBlock.isOff
                    text: roleBlock.isOnDisplay
                          ? "Off: its display shows " + roleBlock.modelData.offShows + " until it's turned back on."
                          : "Off, with no display yet. A display it's given shows " + roleBlock.modelData.offShows
                            + " until it's turned back on."
                    font: Theme.fontCaption
                    color: Theme.warning
                    wrapMode: Text.WordWrap
                }

                VComboBox {
                    id: choice
                    objectName: roleBlock.modelData.role + "DisplayChoice"
                    Layout.fillWidth: true
                    focusPolicy: Qt.NoFocus
                    model: roleBlock.optional ? [{ ref: "", label: "None" }].concat(OutputController.displays)
                                              : OutputController.displays
                    textRole: "label"
                    valueRole: "ref"
                    currentIndex: assignedIndex()
                    displayText: currentIndex < 0 ? "Choose a display" : currentText
                    function assignedIndex(): int {
                        if (count === 0)
                            return -1
                        const role = roleBlock.modelData.role
                        if (roleBlock.optional && !OutputController.chosen.includes(role))
                            return 0
                        // "" means the chosen display is missing or the output is on a stand-in.
                        // It doesn't mean None.
                        const ref = OutputController.assignments[role] ?? ""
                        return ref === "" ? -1 : indexOfValue(ref)
                    }
                    onActivated: {
                        if (currentValue === "")
                            OutputController.unassign(roleBlock.modelData.role)
                        else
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
                            color: Theme.warning
                            font: Theme.fontCaption
                            wrapMode: Text.WordWrap
                        }
                    }
                }

                // How the livestream looks (#386). It draws the slide text over black or over a key color.
                Loader {
                    active: roleBlock.modelData.role === "livestream"
                    visible: active
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.xs
                    sourceComponent: ColumnLayout {
                        spacing: Theme.xs

                        Label {
                            text: "Background"
                            font: Theme.fontCaption
                            color: Theme.textSecondary
                        }

                        RowLayout {
                            spacing: Theme.sm

                            VSegmentedControl {
                                objectName: "livestreamBackground"
                                compact: true
                                segmentFocusPolicy: Qt.NoFocus
                                model: [{ text: "Black", objectName: "livestreamBlack" },
                                        { text: "Key Color", objectName: "livestreamKeyed" }]
                                currentIndex: LivestreamLook.keyed ? 1 : 0
                                onActivated: index => LivestreamLook.keyed = index === 1
                            }

                            VColorSwatch {
                                objectName: "livestreamKeyColor"
                                visible: LivestreamLook.keyed
                                color: LivestreamLook.keyColor
                                tooltipText: "Key color"
                                onClicked: {
                                    keyColorDialog.selectedColor = color
                                    keyColorDialog.open()
                                }
                            }
                        }

                        VCheckBox {
                            objectName: "livestreamLyrics"
                            Layout.fillWidth: true
                            text: "Show the slide text"
                            checked: LivestreamLook.showsLyrics
                            onToggled: {
                                LivestreamLook.showsLyrics = checked
                                checked = Qt.binding(() => LivestreamLook.showsLyrics)
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            text: "A stream encoder keys out the background, so the text shows over the camera."
                                  + " Go to black and go to logo take the text off the stream."
                            font: Theme.fontCaption
                            color: Theme.textSecondary
                            wrapMode: Text.WordWrap
                        }
                    }
                }
            }
        }
    }
}
