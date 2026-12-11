pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Settings → Planning Center: sign in with a Personal Access Token (#52). The token goes to the
// macOS Keychain only after Planning Center accepts it.
ScrollView {
    id: pane
    objectName: "planningCenterPane"
    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
    ScrollBar.vertical: VScrollBar {}

    // Waits until the saved sign-in has been read. Before that, a signed-in operator would
    // be asked to sign in (#284).
    readonly property bool showSignIn: !PlanningCenter.signedIn && !PlanningCenter.loading

    // Settings calls this each time it opens, as the dialog's onOpened did: a token typed
    // earlier isn't left in the fields.
    function shown() {
        appId.text = ""
        secret.text = ""
        if (visible && showSignIn)
            appId.forceActiveFocus()
    }

    Connections {
        target: PlanningCenter
        function onSignInFinished(ok: bool) {
            if (ok)
                secret.text = ""
        }
        function onLoadingChanged() {
            if (pane.visible && pane.showSignIn)
                appId.forceActiveFocus()
        }
    }

    ColumnLayout {
        width: pane.availableWidth
        spacing: Theme.md

        // Signed-in account card
        Rectangle {
            Layout.fillWidth: true
            visible: PlanningCenter.signedIn
            enabled: PlanningCenter.signedIn   // hidden, so a button here mustn't keep the keys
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
                        objectName: "pcoSignOut"
                        text: "Sign out"
                        variant: "ghost"
                        enabled: !PlanningCenter.busy
                        onClicked: PlanningCenter.signOut()
                    }
                }
            }
        }

        Label {
            objectName: "pcoChecking"
            Layout.fillWidth: true
            visible: PlanningCenter.loading
            text: "Checking your Planning Center sign-in…"
            font: Theme.fontBody
            color: Theme.textSecondary
            wrapMode: Text.WordWrap
        }

        // Signed-out instructions and PAT fields
        Label {
            Layout.fillWidth: true
            visible: pane.showSignIn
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
            visible: pane.showSignIn
            enabled: pane.showSignIn   // hidden, so a field here mustn't keep the keys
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
            visible: pane.showSignIn
            enabled: pane.showSignIn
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

        VButton {
            objectName: "pcoSignIn"
            text: "Sign in"
            variant: "primary"
            visible: pane.showSignIn
            enabled: pane.showSignIn && !PlanningCenter.busy && appId.text !== "" && secret.text !== ""
            onClicked: PlanningCenter.signIn(appId.text, secret.text)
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
