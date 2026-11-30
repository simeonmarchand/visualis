pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Sign in to Planning Center with a Personal Access Token (#52). The token goes to the
// macOS Keychain only after Planning Center accepts it.
Dialog {
    id: dialog
    objectName: "planningCenterDialog"
    title: "Planning Center"
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: parent ? Math.min(540, parent.width - 48) : 540
    height: parent ? Math.min(implicitHeight, Math.max(240, parent.height - 48)) : implicitHeight
    padding: 20

    onOpened: {
        appId.text = ""
        secret.text = ""
        if (!PlanningCenter.signedIn)
            appId.forceActiveFocus()
    }

    Connections {
        target: PlanningCenter
        function onSignInFinished(ok: bool) {
            if (ok)
                secret.text = ""
        }
    }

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

    contentItem: ScrollView {
        id: bodyScroll
        clip: true
        contentWidth: availableWidth
        implicitHeight: bodyCol.implicitHeight
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: VScrollBar {}

        ColumnLayout {
            id: bodyCol
            width: bodyScroll.availableWidth
            spacing: Theme.md

            // Signed-in account card
            Rectangle {
                Layout.fillWidth: true
                visible: PlanningCenter.signedIn
                radius: Theme.radiusMd
                color: Theme.bgSurface
                border.width: 1
                border.color: Theme.borderSubtle
                implicitHeight: signedInCol.implicitHeight + Theme.lg * 2

                ColumnLayout {
                    id: signedInCol
                    anchors {
                        left: parent.left
                        right: parent.right
                        verticalCenter: parent.verticalCenter
                        leftMargin: Theme.lg
                        rightMargin: Theme.lg
                    }
                    spacing: Theme.md

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: Theme.sm

                        VBadge {
                            text: "Connected"
                            tone: "success"
                            showDot: true
                        }

                        Label {
                            Layout.fillWidth: true
                            text: PlanningCenter.organization !== ""
                                  ? "Signed in to <b>" + PlanningCenter.organization + "</b>."
                                  : "Signed in."
                            textFormat: Text.StyledText
                            font: Theme.fontBody
                            color: Theme.textPrimary
                            wrapMode: Text.WordWrap
                        }
                    }

                    RowLayout {
                        spacing: Theme.sm

                        VButton {
                            text: "Test connection"
                            iconName: "refresh-cw"
                            variant: "secondary"
                            enabled: !PlanningCenter.busy
                            onClicked: PlanningCenter.testConnection()
                        }

                        VButton {
                            text: "Sign out"
                            variant: "ghost"
                            enabled: !PlanningCenter.busy
                            onClicked: PlanningCenter.signOut()
                        }
                    }
                }
            }

            // Signed-out instructions and PAT fields
            Label {
                Layout.fillWidth: true
                visible: !PlanningCenter.signedIn
                wrapMode: Text.WordWrap
                textFormat: Text.StyledText
                font: Theme.fontBody
                color: Theme.textSecondary
                linkColor: Theme.accent
                onLinkActivated: link => Qt.openUrlExternally(link)
                text: "Make a Personal Access Token at "
                      + "<a href=\"https://api.planningcenteronline.com/oauth/applications\">api.planningcenteronline.com</a>. "
                      + "<b>Switch to your church's organization first</b>: a token only sees the organization it was made in."
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !PlanningCenter.signedIn
                spacing: Theme.xs + 2

                Label {
                    text: "Application ID"
                    font: Theme.fontSection
                    color: Theme.textTertiary
                }

                TextField {
                    id: appId
                    objectName: "pcoAppId"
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
                    placeholderText: "Application ID"
                    KeyNavigation.tab: secret
                    onAccepted: secret.forceActiveFocus()

                    background: Rectangle {
                        radius: Theme.radiusSm
                        color: Theme.bgSurface
                        border.width: appId.activeFocus ? 1.5 : 1
                        border.color: appId.activeFocus
                                      ? Theme.accent
                                      : (appId.hovered ? Theme.borderStrong : Theme.borderDefault)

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
                visible: !PlanningCenter.signedIn
                spacing: Theme.xs + 2

                Label {
                    text: "Secret"
                    font: Theme.fontSection
                    color: Theme.textTertiary
                }

                TextField {
                    id: secret
                    objectName: "pcoSecret"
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
                    placeholderText: "Secret"
                    echoMode: TextInput.Password
                    onAccepted: {
                        if (!PlanningCenter.busy && appId.text !== "" && secret.text !== "")
                            PlanningCenter.signIn(appId.text, secret.text)
                    }

                    background: Rectangle {
                        radius: Theme.radiusSm
                        color: Theme.bgSurface
                        border.width: secret.activeFocus ? 1.5 : 1
                        border.color: secret.activeFocus
                                      ? Theme.accent
                                      : (secret.hovered ? Theme.borderStrong : Theme.borderDefault)

                        Behavior on border.color {
                            ColorAnimation {
                                duration: Theme.durationFast
                                easing.type: Theme.easingType
                            }
                        }
                    }
                }
            }

            Label {
                objectName: "pcoStatus"
                Layout.fillWidth: true
                visible: text !== ""
                text: PlanningCenter.status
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

            Item {
                Layout.fillWidth: true
                visible: PlanningCenter.signedIn
            }

            VButton {
                text: "Close"
                variant: PlanningCenter.signedIn ? "primary" : "secondary"
                onClicked: dialog.reject()
            }

            Item {
                Layout.fillWidth: true
                visible: !PlanningCenter.signedIn
            }

            VButton {
                text: "Sign in"
                variant: "primary"
                visible: !PlanningCenter.signedIn
                enabled: !PlanningCenter.busy && appId.text !== "" && secret.text !== ""
                onClicked: PlanningCenter.signIn(appId.text, secret.text)
            }
        }
    }
}
