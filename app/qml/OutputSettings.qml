pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Output displays, stage template, background, and Planning Center controls.
// Designed for the right rail and standalone test instantiation (tst_outputs).
ColumnLayout {
    id: settings
    spacing: Theme.md

    // When hosted inside Main.qml, Main surfaces display and background alerts in the
    // always-visible top safety banner strip so collapsing the right rail never hides them.
    property bool showInlineAlerts: true
    readonly property bool dialogOpen: backgroundPicker.visible || pcoDialog.visible || planPicker.visible

    signal templatesRequested()

    component SettingsCard: Rectangle {
        id: card
        default property alias body: cardColumn.data
        property string title: ""
        property string iconName: ""
        property alias headerExtra: headerExtraRow.data

        Layout.fillWidth: true
        implicitWidth: Math.max(200, cardColumn.implicitWidth + Theme.md * 2)
        implicitHeight: cardWrapper.implicitHeight + Theme.md * 2
        radius: Theme.radiusMd
        color: Theme.bgSurface
        border.width: 1
        border.color: Theme.borderSubtle

        ColumnLayout {
            id: cardWrapper
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.md
            spacing: Theme.sm

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.xs + 2

                VIcon {
                    visible: card.iconName !== ""
                    name: card.iconName
                    size: 13
                    color: Theme.textTertiary
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    text: card.title
                    font: Theme.fontSection
                    color: Theme.textSecondary
                    elide: Text.ElideRight
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignVCenter
                }

                RowLayout {
                    id: headerExtraRow
                    spacing: Theme.xs
                }
            }

            ColumnLayout {
                id: cardColumn
                Layout.fillWidth: true
                spacing: Theme.sm
            }
        }
    }

    component DarkComboBox: ComboBox {
        id: combo
        implicitHeight: 28
        leftPadding: Theme.sm + 2
        rightPadding: 26
        topPadding: 0
        bottomPadding: 0
        font: Theme.fontBody
        hoverEnabled: true
        opacity: enabled ? 1.0 : 0.45

        indicator: VIcon {
            x: combo.width - width - Theme.sm
            y: (combo.height - height) / 2
            name: "chevron-down"
            size: 14
            color: combo.hovered || combo.pressed ? Theme.textPrimary : Theme.textSecondary
        }

        contentItem: Text {
            text: combo.displayText
            font: combo.font
            color: combo.currentIndex >= 0 ? Theme.textPrimary : Theme.textSecondary
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: combo.down ? Theme.bgSurfacePressed : (combo.hovered ? Theme.bgSurfaceHover : Theme.bgPanel)
            border.width: 1
            border.color: combo.pressed ? Theme.accent : (combo.hovered ? Theme.borderStrong : Theme.borderDefault)

            Behavior on color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }
        }

        delegate: ItemDelegate {
            id: comboItem
            required property var modelData
            required property int index
            readonly property bool selected: combo.currentIndex === index
            readonly property string labelText: combo.textRole !== "" && modelData && typeof modelData === "object"
                ? String(modelData[combo.textRole] ?? "") : String(modelData ?? "")

            width: ListView.view ? ListView.view.width : Math.max(160, combo.width - Theme.sm)
            height: 28
            padding: 0
            hoverEnabled: true
            highlighted: combo.highlightedIndex === index

            contentItem: RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm
                spacing: Theme.xs + 2

                VIcon {
                    visible: comboItem.selected
                    name: "check"
                    size: 13
                    color: Theme.accent
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    Layout.fillWidth: true
                    text: comboItem.labelText
                    font: comboItem.selected ? Theme.fontBodyMedium : Theme.fontBody
                    color: comboItem.selected || comboItem.highlighted ? Theme.textPrimary : Theme.textSecondary
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                }
            }

            background: Rectangle {
                radius: Theme.radiusSm
                color: comboItem.selected ? Theme.accentMuted
                     : (comboItem.highlighted ? Theme.bgSurfaceHover : "transparent")
            }
        }

        popup: Popup {
            id: popupBox
            x: Math.min(0, combo.width - width)
            y: combo.height + 2
            width: Math.max(combo.width, 140)
            implicitHeight: Math.min(260, popupList.contentHeight + topPadding + bottomPadding)
            margins: Theme.sm
            padding: Theme.xs

            contentItem: ListView {
                id: popupList
                clip: true
                implicitHeight: contentHeight
                model: popupBox.visible ? combo.delegateModel : null
                currentIndex: combo.highlightedIndex
                boundsBehavior: Flickable.StopAtBounds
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

    QtObject {
        readonly property BackgroundPicker picker: BackgroundPicker {
            id: backgroundPicker
            objectName: "backgroundPicker"
            parent: settings.Overlay.overlay ? settings.Overlay.overlay : settings
            anchors.centerIn: parent
            margins: Theme.sm
            currentId: LiveState.backgroundId
            // With the live item's template's background transition.
            onChosen: id => LiveState.pickBackground(id)
        }
    }
    PlanningCenterDialog { id: pcoDialog }
    PlanPickerDialog { id: planPicker }

    // Card 1: Displays & Stage Template
    SettingsCard {
        title: "Displays"
        iconName: "monitor"

        Rectangle {
            objectName: settings.showInlineAlerts ? "identicalDisplays" : ""
            Layout.fillWidth: true
            visible: settings.showInlineAlerts && OutputController.identicalDisplays.length > 0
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
            objectName: settings.showInlineAlerts ? "displaysSettling" : ""
            Layout.fillWidth: true
            visible: settings.showInlineAlerts && OutputController.settling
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

                DarkComboBox {
                    id: choice
                    objectName: roleBlock.modelData.role + "DisplayChoice"
                    Layout.fillWidth: true
                    focusPolicy: Qt.NoFocus   // arrow keys belong to the slides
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

                        DarkComboBox {
                            id: stageTemplate
                            objectName: "stageTemplateChoice"
                            Layout.fillWidth: true
                            focusPolicy: Qt.NoFocus   // arrow keys belong to the slides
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

    // Card 2: Background & Templates
    SettingsCard {
        title: "Background"
        iconName: "image"
        headerExtra: Label {
            objectName: "backgroundStatus"
            text: BackgroundPlayer.status
            font: Theme.fontCaption
            color: Theme.textSecondary
            elide: Text.ElideRight
            Layout.maximumWidth: 140
        }

        Flow {
            Layout.fillWidth: true
            spacing: Theme.xs + 2

            VButton {
                objectName: "chooseBackground"
                text: "Choose…"
                iconName: "image"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                enabled: SongLibrary.error === ""
                onClicked: backgroundPicker.open()
            }
            VButton {
                text: "None"
                variant: "ghost"
                compact: true
                focusPolicy: Qt.NoFocus
                enabled: LiveState.backgroundId !== ""
                onClicked: LiveState.pickBackground("")
            }
            VButton {
                objectName: "showBackground"
                text: "Show"
                iconName: "eye"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                visible: LiveState.backgroundCleared
                onClicked: Commands.run("show_background")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Label {
                text: "Still scaling"
                font: Theme.fontCaption
                color: Theme.textSecondary
            }

            Item { Layout.fillWidth: true }

            DarkComboBox {
                id: fillModeCombo
                objectName: "backgroundFillMode"
                Layout.preferredWidth: 100
                focusPolicy: Qt.NoFocus   // arrow keys belong to the slides
                model: [{ text: "Fill", value: "fill" }, { text: "Fit", value: "fit" }]
                textRole: "text"
                valueRole: "value"
                function fillIndex(): int { return count > 0 ? indexOfValue(BackgroundPlayer.fillMode) : -1 }
                currentIndex: fillIndex()
                onActivated: {
                    BackgroundPlayer.fillMode = currentValue
                    currentIndex = Qt.binding(fillModeCombo.fillIndex)
                }

                VTooltip {
                    visible: fillModeCombo.hovered
                    text: "Stills: fill the output, cropping the edges, or fit inside it with bars"
                }
            }
        }

        Label {
            objectName: settings.showInlineAlerts ? "backgroundAlert" : ""
            readonly property string message: LiveState.backgroundAlert !== "" ? LiveState.backgroundAlert : BackgroundPlayer.alert
            Layout.fillWidth: true
            visible: settings.showInlineAlerts && message !== ""
            text: message
            font: Theme.fontCaption
            color: Theme.cued
            wrapMode: Text.WordWrap
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 1
            color: Theme.borderSubtle
        }

        VButton {
            objectName: "templatesButton"
            Layout.fillWidth: true
            text: "Templates…"
            iconName: "palette"
            variant: "secondary"
            compact: true
            focusPolicy: Qt.NoFocus
            onClicked: settings.templatesRequested()
        }
    }

    // Card 3: Planning Center
    SettingsCard {
        title: "Planning Center"
        iconName: "cloud-download"
        headerExtra: VBadge {
            tone: PlanningCenter.signedIn ? "success" : "neutral"
            showDot: PlanningCenter.signedIn
            text: PlanningCenter.signedIn
                  ? (PlanningCenter.organization !== "" ? PlanningCenter.organization : "Signed in")
                  : "Signed out"
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.xs + 2

            VButton {
                objectName: "planningCenterButton"
                Layout.fillWidth: true
                text: PlanningCenter.signedIn ? "Account…" : "Sign in…"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: pcoDialog.open()
            }
            VButton {
                objectName: "importPlanButton"
                Layout.fillWidth: true
                text: "Import plan…"
                iconName: "cloud-download"
                variant: "primary"
                compact: true
                visible: PlanningCenter.signedIn
                focusPolicy: Qt.NoFocus
                onClicked: planPicker.open()
            }
        }
    }
}
