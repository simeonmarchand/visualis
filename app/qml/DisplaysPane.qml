pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The Displays tab in Settings (#261). It shows the display each output is on, the output's
// status, the stage template, the output's mask (#436), and how the livestream output looks (#386).
// The operator sets it up once per room. The operator window's banners say when a display needs
// checking. The banners and the toolbar's output pill open this tab.
ScrollView {
    id: pane
    objectName: "displaysPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    signal outputWindowRequested(string role)

    // Puts the pattern up. If it would hide something live, asks first.
    function pickPattern(kind: int, role: string) {
        patternQuestion.message = TestPattern.question(kind, role)
        if (patternQuestion.message === "") {
            TestPattern.choose(kind, role)
            return
        }
        patternQuestion.kind = kind
        patternQuestion.role = role
        patternQuestion.open()
    }

    OutputOffDialog {
        id: outputOffQuestion
        objectName: "displaysAudienceOffDialog"
    }

    VMenu {
        id: outputMenu
        objectName: "outputMenu"
        property string role: ""

        VMenuItem {
            objectName: "outputInWindowItem"
            text: "Show in a Window"
            onTriggered: pane.outputWindowRequested(outputMenu.role)
        }
        // This comes last, as in the toolbar's menu, because it changes what people see.
        VMenuSeparator {}
        VMenuItem {
            objectName: "toggleOutputItem"
            text: OutputController.turnedOff.includes(outputMenu.role) ? "Turn On" : "Turn Off"
            onTriggered: outputOffQuestion.toggle(outputMenu.role)
        }
    }

    ConfirmDialog {
        id: patternQuestion
        objectName: "testPatternQuestion"
        property int kind: TestPattern.None
        property string role: ""
        title: "Show the test pattern?"
        acceptText: "Show Pattern"
        onAccepted: TestPattern.choose(kind, role)
    }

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

            delegate: Item {
                id: roleBlock
                required property var modelData
                required property int index
                readonly property bool isOnDisplay: OutputController.onDisplay.includes(roleBlock.modelData.role)
                readonly property bool isOff: OutputController.turnedOff.includes(roleBlock.modelData.role)
                objectName: modelData.role + "Block"
                Layout.fillWidth: true
                implicitHeight: blockColumn.implicitHeight

                ColumnLayout {
                    id: blockColumn
                    anchors.fill: parent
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
                            onClicked: outputOffQuestion.toggle(roleBlock.modelData.role)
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

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.sm

                        OutputDisplayChoice {
                            Layout.fillWidth: true
                            output: roleBlock.modelData
                        }

                        VButton {
                            objectName: roleBlock.modelData.role + "InWindowButton"
                            text: "Show in a Window"
                            variant: "secondary"
                            compact: true
                            focusPolicy: Qt.NoFocus
                            onClicked: pane.outputWindowRequested(roleBlock.modelData.role)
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

                    Loader {
                        active: OutputMasks.roles.includes(roleBlock.modelData.role)
                        visible: active
                        Layout.fillWidth: true
                        Layout.topMargin: Theme.xs
                        sourceComponent: OutputMaskControls {
                            role: roleBlock.modelData.role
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

                MenuTarget {
                    anchors.fill: parent
                    key: "output:" + roleBlock.modelData.role
                    menuFor: () => {
                        outputMenu.role = roleBlock.modelData.role
                        return outputMenu
                    }
                }
            }
        }

        VSectionHeader {
            Layout.fillWidth: true
            title: "Test pattern"
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            VComboBox {
                id: patternChoice
                objectName: "testPatternChoice"
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                model: TestPattern.kinds
                textRole: "name"
                valueRole: "kind"
                currentIndex: TestPattern.kind
                onActivated: {
                    pane.pickPattern(currentValue, TestPattern.role)
                    // Until the operator answers a question, this shows the pattern that's up now.
                    currentIndex = Qt.binding(() => TestPattern.kind)
                }
            }

            VComboBox {
                id: patternOutput
                objectName: "testPatternOutput"
                Layout.fillWidth: true
                focusPolicy: Qt.NoFocus
                model: [{ role: "", title: "All outputs" }].concat(OutputController.roles)
                textRole: "title"
                valueRole: "role"
                currentIndex: roleIndex()
                // Reads `count` so that this runs again after the model loads.
                function roleIndex(): int { return count > 0 ? indexOfValue(TestPattern.role) : -1 }
                onActivated: {
                    pane.pickPattern(TestPattern.kind, currentValue)
                    currentIndex = Qt.binding(patternOutput.roleIndex)
                }
            }
        }

        Label {
            objectName: "testPatternStatus"
            Layout.fillWidth: true
            visible: text !== ""
            text: TestPattern.status
            font: Theme.fontCaption
            color: Theme.warning
            wrapMode: Text.WordWrap
        }

        Label {
            Layout.fillWidth: true
            text: "Checks focus, color and edges before a service. It ends on Clear All, when a slide goes live, or when Settings closes."
            font: Theme.fontCaption
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }

        VSectionHeader {
            Layout.fillWidth: true
            title: "Performance"
        }

        VCheckBox {
            objectName: "performanceStatsOn"
            Layout.fillWidth: true
            text: "Show performance statistics on the outputs"
            checked: PerformanceStats.on
            onToggled: {
                PerformanceStats.on = checked
                checked = Qt.binding(() => PerformanceStats.on)
            }
        }

        Label {
            Layout.fillWidth: true
            text: "The audience sees them too, and so does a keyed livestream. They show in a corner of every output"
                  + " until you turn them off or quit Visualis."
            font: Theme.fontCaption
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }
    }
}
