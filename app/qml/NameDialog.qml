pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Asks for a name, and optionally some text: new and renamed services, headers, text items.
Dialog {
    id: dialog
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(440, parent.width - 48) : 440
    height: parent ? Math.min(implicitHeight, Math.max(200, parent.height - 48)) : implicitHeight
    padding: 20

    property string placeholder: "Name"
    property bool withBody: false
    property string initialName: ""

    signal chosen(string name, string body)

    onOpened: {
        nameField.text = initialName
        bodyArea.text = ""
        nameField.selectAll()
        nameField.forceActiveFocus()
    }
    onAccepted: chosen(nameField.text, bodyArea.text)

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
                name: "edit"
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
                text: dialog.withBody ? "Title" : "Name"
                font: Theme.fontSection
                color: Theme.textTertiary
            }

            TextField {
                id: nameField
                objectName: "nameField"
                Layout.fillWidth: true
                implicitHeight: 34
                font: Theme.fontBody
                color: Theme.textPrimary
                placeholderTextColor: Theme.textTertiary
                selectionColor: Theme.accentMuted
                selectedTextColor: Theme.textPrimary
                selectByMouse: true
                verticalAlignment: TextInput.AlignVCenter
                leftPadding: Theme.md - 2
                rightPadding: Theme.md - 2
                placeholderText: dialog.placeholder
                KeyNavigation.tab: dialog.withBody ? bodyArea : null
                onAccepted: dialog.accept()

                background: Rectangle {
                    radius: Theme.radiusSm
                    color: Theme.bgSurface
                    border.width: nameField.activeFocus ? 1.5 : 1
                    border.color: nameField.activeFocus
                                  ? Theme.accent
                                  : (nameField.hovered ? Theme.borderStrong : Theme.borderDefault)

                    Behavior on border.color {
                        ColorAnimation {
                            duration: Theme.durationFast
                            easing.type: Theme.easingType
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: dialog.withBody
            visible: dialog.withBody
            spacing: Theme.xs + 2

            Label {
                text: "Slide Text"
                font: Theme.fontSection
                color: Theme.textTertiary
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 80
                Layout.preferredHeight: 132
                radius: Theme.radiusSm
                color: Theme.bgSurface
                border.width: bodyArea.activeFocus ? 1.5 : 1
                border.color: bodyArea.activeFocus
                              ? Theme.accent
                              : (bodyArea.hovered ? Theme.borderStrong : Theme.borderDefault)

                Behavior on border.color {
                    ColorAnimation {
                        duration: Theme.durationFast
                        easing.type: Theme.easingType
                    }
                }

                ScrollView {
                    anchors.fill: parent
                    anchors.margins: 1
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ScrollBar.vertical: VScrollBar {}

                    TextArea {
                        id: bodyArea
                        font: Theme.fontBody
                        color: Theme.textPrimary
                        placeholderTextColor: Theme.textTertiary
                        selectionColor: Theme.accentMuted
                        selectedTextColor: Theme.textPrimary
                        selectByMouse: true
                        padding: Theme.md - 2
                        placeholderText: "Text (leave empty for a blank slide)"
                        wrapMode: TextArea.Wrap
                        background: Item {}
                    }
                }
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
                text: "Cancel"
                variant: "secondary"
                onClicked: dialog.reject()
            }

            Item { Layout.fillWidth: true }

            VButton {
                text: "OK"
                variant: "primary"
                onClicked: dialog.accept()
            }
        }
    }
}
