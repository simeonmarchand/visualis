pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Live safety and status banners, above the panes: they stay visible when the right rail is
// collapsed, and the strip collapses when none is showing.
Rectangle {
    id: bannersStrip
    signal displaySettingsRequested()   // a display banner's Displays…
    readonly property string backgroundAlertMessage: LiveState.backgroundAlert !== "" ? LiveState.backgroundAlert : BackgroundPlayer.alert
    readonly property bool anyBanner: Recovery.message !== ""
                                      || liveRefusal.reason !== ""
                                      || LiveState.heldBack !== ""
                                      || SongLibrary.error !== ""
                                      || bannersStrip.backgroundAlertMessage !== ""
                                      || OutputController.identicalDisplays.length > 0
                                      || OutputController.missingOutputs.length > 0
                                      || OutputController.settling
    Layout.fillWidth: true
    visible: anyBanner
    implicitHeight: bannersCol.implicitHeight + Theme.sm * 2
    color: Theme.bgWindow

    ColumnLayout {
        id: bannersCol
        anchors.fill: parent
        anchors.leftMargin: Theme.md
        anchors.rightMargin: Theme.md
        anchors.topMargin: Theme.sm
        anchors.bottomMargin: Theme.sm
        spacing: Theme.xs + 2

        Rectangle {
            objectName: "recoveryMessage"
            Layout.fillWidth: true
            visible: Recovery.message !== ""
            implicitHeight: recoveryRow.implicitHeight + Theme.sm
            radius: Theme.radiusSm
            color: Theme.warningMuted
            border.width: 1
            border.color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.4)

            RowLayout {
                id: recoveryRow
                anchors.fill: parent
                anchors.leftMargin: Theme.sm + 2
                anchors.rightMargin: Theme.sm
                anchors.topMargin: Theme.xs
                anchors.bottomMargin: Theme.xs
                spacing: Theme.sm

                VIcon {
                    name: "alert-triangle"
                    size: 14
                    color: Theme.warning
                    Layout.alignment: Qt.AlignVCenter
                }
                Label {
                    Layout.fillWidth: true
                    text: Recovery.message
                    wrapMode: Text.WordWrap
                    font: Theme.fontBody
                    color: Theme.textPrimary
                }
                VButton {
                    text: "OK"
                    variant: "secondary"
                    compact: true
                    focusPolicy: Qt.NoFocus
                    onClicked: Recovery.dismiss()
                }
            }
        }

        // A song too big to take live (#83): what was live stays, and this says why.
        Rectangle {
            id: liveRefusal
            property string reason: ""
            objectName: "liveRefusal"
            Layout.fillWidth: true
            visible: reason !== ""
            implicitHeight: refusalRow.implicitHeight + Theme.sm
            radius: Theme.radiusSm
            color: Theme.warningMuted
            border.width: 1
            border.color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.4)

            Connections {
                target: LiveState
                function onRefused(reason: string) { liveRefusal.reason = reason }
            }

            RowLayout {
                id: refusalRow
                anchors.fill: parent
                anchors.leftMargin: Theme.sm + 2
                anchors.rightMargin: Theme.sm
                anchors.topMargin: Theme.xs
                anchors.bottomMargin: Theme.xs
                spacing: Theme.sm

                VIcon {
                    name: "alert-circle"
                    size: 14
                    color: Theme.warning
                    Layout.alignment: Qt.AlignVCenter
                }
                Label {
                    Layout.fillWidth: true
                    text: liveRefusal.reason
                    wrapMode: Text.WordWrap
                    font: Theme.fontBody
                    color: Theme.textPrimary
                }
                VButton {
                    text: "OK"
                    variant: "secondary"
                    compact: true
                    focusPolicy: Qt.NoFocus
                    onClicked: liveRefusal.reason = ""
                }
            }
        }

        // The live song changed so it can't show (deleted, or over the limits): the audience
        // keeps the copy it has until another item goes live (#93).
        Rectangle {
            objectName: "liveHeldBack"
            readonly property string text: LiveState.heldBack
            Layout.fillWidth: true
            visible: LiveState.heldBack !== ""
            implicitHeight: heldBackRow.implicitHeight + Theme.sm
            radius: Theme.radiusSm
            color: Theme.warningMuted
            border.width: 1
            border.color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.4)

            RowLayout {
                id: heldBackRow
                anchors.fill: parent
                anchors.leftMargin: Theme.sm + 2
                anchors.rightMargin: Theme.sm + 2
                anchors.topMargin: Theme.xs
                anchors.bottomMargin: Theme.xs
                spacing: Theme.sm

                VIcon {
                    name: "alert-triangle"
                    size: 14
                    color: Theme.warning
                    Layout.alignment: Qt.AlignVCenter
                }
                Label {
                    Layout.fillWidth: true
                    text: LiveState.heldBack
                    wrapMode: Text.WordWrap
                    font: Theme.fontBody
                    color: Theme.textPrimary
                }
            }
        }

        Rectangle {
            objectName: "libraryError"
            readonly property string text: "The song library couldn't be opened: " + SongLibrary.error
            Layout.fillWidth: true
            visible: SongLibrary.error !== ""
            implicitHeight: libraryErrorRow.implicitHeight + Theme.sm
            radius: Theme.radiusSm
            color: Theme.dangerMuted
            border.width: 1
            border.color: Qt.rgba(Theme.danger.r, Theme.danger.g, Theme.danger.b, 0.45)

            RowLayout {
                id: libraryErrorRow
                anchors.fill: parent
                anchors.leftMargin: Theme.sm + 2
                anchors.rightMargin: Theme.sm + 2
                anchors.topMargin: Theme.xs
                anchors.bottomMargin: Theme.xs
                spacing: Theme.sm

                VIcon {
                    name: "alert-circle"
                    size: 14
                    color: Theme.danger
                    Layout.alignment: Qt.AlignVCenter
                }
                Label {
                    Layout.fillWidth: true
                    text: "The song library couldn't be opened: " + SongLibrary.error
                    wrapMode: Text.WordWrap
                    font: Theme.fontBody
                    color: Theme.textPrimary
                }
            }
        }

        // Background failure or missing-file alert: always visible even when the right rail is collapsed.
        Rectangle {
            objectName: "backgroundAlert"
            readonly property string text: bannersStrip.backgroundAlertMessage
            Layout.fillWidth: true
            visible: text !== ""
            implicitHeight: bgAlertRow.implicitHeight + Theme.sm
            radius: Theme.radiusSm
            color: Theme.warningMuted
            border.width: 1
            border.color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.4)

            RowLayout {
                id: bgAlertRow
                anchors.fill: parent
                anchors.leftMargin: Theme.sm + 2
                anchors.rightMargin: Theme.sm + 2
                anchors.topMargin: Theme.xs
                anchors.bottomMargin: Theme.xs
                spacing: Theme.sm

                VIcon {
                    name: "alert-triangle"
                    size: 14
                    color: Theme.warning
                    Layout.alignment: Qt.AlignVCenter
                }
                Label {
                    Layout.fillWidth: true
                    text: bannersStrip.backgroundAlertMessage
                    wrapMode: Text.WordWrap
                    font: Theme.fontBody
                    color: Theme.textPrimary
                }
            }
        }

        // Identical displays warning: stays visible even when the right rail is collapsed.
        Rectangle {
            objectName: "identicalDisplays"
            Layout.fillWidth: true
            visible: OutputController.identicalDisplays.length > 0
            implicitHeight: identicalRow.implicitHeight + Theme.sm
            radius: Theme.radiusSm
            color: Theme.warningMuted
            border.width: 1
            border.color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.4)

            RowLayout {
                id: identicalRow
                anchors.fill: parent
                anchors.leftMargin: Theme.sm + 2
                anchors.rightMargin: Theme.sm
                anchors.topMargin: Theme.xs
                anchors.bottomMargin: Theme.xs
                spacing: Theme.sm

                VIcon {
                    name: "alert-triangle"
                    size: 14
                    color: Theme.warning
                    Layout.alignment: Qt.AlignVCenter
                }
                Label {
                    Layout.fillWidth: true
                    text: "Identical displays (" + OutputController.identicalDisplays.join(", ")
                          + ") are told apart by position. Check each output is on the right one."
                    wrapMode: Text.WordWrap
                    font: Theme.fontBody
                    color: Theme.textPrimary
                }
                VButton {
                    objectName: "openDisplaySettings"
                    text: "Displays…"
                    variant: "ghost"
                    compact: true
                    focusPolicy: Qt.NoFocus
                    onClicked: bannersStrip.displaySettingsRequested()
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

        // An output whose chosen display can't be used isn't showing (#261): the operator may not
        // see that from here, so say so, with the way to fix it.
        Rectangle {
            id: waitingBanner
            objectName: "outputsWaiting"
            readonly property string text: OutputController.missingOutputs
                .map(m => (m.role === "stage" ? "Stage" : "Audience") + " isn't showing: " + m.reason + ".")
                .join(" ")
            Layout.fillWidth: true
            visible: OutputController.missingOutputs.length > 0
            implicitHeight: waitingRow.implicitHeight + Theme.sm
            radius: Theme.radiusSm
            color: Theme.warningMuted
            border.width: 1
            border.color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.4)

            RowLayout {
                id: waitingRow
                anchors.fill: parent
                anchors.leftMargin: Theme.sm + 2
                anchors.rightMargin: Theme.sm
                anchors.topMargin: Theme.xs
                anchors.bottomMargin: Theme.xs
                spacing: Theme.sm

                VIcon {
                    name: "monitor"
                    size: 14
                    color: Theme.warning
                    Layout.alignment: Qt.AlignVCenter
                }
                Label {
                    Layout.fillWidth: true
                    text: waitingBanner.text
                    wrapMode: Text.WordWrap
                    font: Theme.fontBody
                    color: Theme.textPrimary
                }
                VButton {
                    objectName: "outputsWaitingDisplays"
                    text: "Displays…"
                    variant: "secondary"
                    compact: true
                    focusPolicy: Qt.NoFocus
                    onClicked: bannersStrip.displaySettingsRequested()
                }
            }
        }

        // Display reconnect settling banner: stays visible even when the right rail is collapsed.
        Rectangle {
            objectName: "displaysSettling"
            readonly property string text: "Displays are reconnecting…"
            Layout.fillWidth: true
            visible: OutputController.settling
            implicitHeight: settlingRow.implicitHeight + Theme.sm
            radius: Theme.radiusSm
            color: Theme.warningMuted
            border.width: 1
            border.color: Qt.rgba(Theme.warning.r, Theme.warning.g, Theme.warning.b, 0.4)

            RowLayout {
                id: settlingRow
                anchors.fill: parent
                anchors.leftMargin: Theme.sm + 2
                anchors.rightMargin: Theme.sm + 2
                anchors.topMargin: Theme.xs
                anchors.bottomMargin: Theme.xs
                spacing: Theme.sm

                VIcon {
                    name: "refresh-cw"
                    size: 14
                    color: Theme.warning
                    Layout.alignment: Qt.AlignVCenter
                }
                Label {
                    Layout.fillWidth: true
                    text: "Displays are reconnecting…"
                    wrapMode: Text.WordWrap
                    font: Theme.fontBody
                    color: Theme.textPrimary
                }
            }
        }
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.borderSubtle
    }
}
