pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// Live safety and status banners, above the panes: they stay visible when the right rail is
// collapsed, and the strip collapses when none is showing.
Rectangle {
    id: bannersStrip
    signal displaySettingsRequested()   // a display banner's Displays…
    signal libraryImportDetailsRequested()   // the import banner's Show or Details
    // A library import whose dialog was hidden (#540): running, or how it ended. Main sets them.
    property bool libraryImportRunning: false
    property string libraryImportOutcome: ""   // empty for no banner
    // The import failed or left things out, so its report has to be seen: only Details clears it.
    property bool libraryImportNeedsLook: false
    signal slideExportDetailsRequested()   // the slide export banner's Show or Details
    signal slideExportDismissed()          // its OK
    // Whether the dialog of a slide export (#606) was hidden while the export ran. Main sets this.
    property bool slideExportHidden: false
    readonly property string backgroundAlertMessage: LiveState.backgroundAlert || BackgroundSequence.alert || BackgroundPlayer.alert
    readonly property bool anyBanner: Recovery.message !== ""
                                      || liveRefusal.reason !== ""
                                      || LiveState.heldBack !== ""
                                      || SongLibrary.error !== ""
                                      || HeldTyping.deletedMessage !== ""
                                      || bannersStrip.backgroundAlertMessage !== ""
                                      || TestPattern.status !== ""
                                      || PerformanceStats.on
                                      || OutputController.identicalDisplays.length > 0
                                      || OutputController.missingOutputs.length > 0
                                      || OutputController.settling
                                      || libraryImportRunning || libraryImportOutcome !== ""
                                      || slideExportHidden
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

        VCallout {
            objectName: "recoveryMessage"
            Layout.fillWidth: true
            visible: Recovery.message !== ""
            compact: true
            icon: "alert-triangle"
            text: Recovery.message

            VButton {
                text: "OK"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: Recovery.dismiss()
            }
        }

        // A song too big to take live (#83): what was live stays, and this says why.
        Connections {
            target: LiveState
            function onRefused(reason: string) { liveRefusal.reason = reason }
        }
        // A passage looked up that couldn't go live, or what it warned about (#416).
        Connections {
            target: PassageLookup
            function onReported(message: string) { liveRefusal.reason = message }
        }
        VCallout {
            id: liveRefusal
            property string reason: ""
            objectName: "liveRefusal"
            Layout.fillWidth: true
            visible: reason !== ""
            compact: true
            icon: "alert-circle"
            text: reason

            VButton {
                text: "OK"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: liveRefusal.reason = ""
            }
        }

        // The live song changed so it can't show (deleted, or over the limits): the audience
        // keeps the copy it has until another item goes live (#93).
        VCallout {
            objectName: "liveHeldBack"
            Layout.fillWidth: true
            visible: text !== ""
            compact: true
            icon: "alert-triangle"
            text: LiveState.heldBack
        }

        VCallout {
            objectName: "libraryError"
            Layout.fillWidth: true
            visible: SongLibrary.error !== ""
            compact: true
            tone: "danger"
            icon: "alert-circle"
            text: "The song library couldn't be opened: " + SongLibrary.error
        }

        // For a deleted song's typing that Reflow held (#581). It stays until the operator dismisses it.
        VCallout {
            objectName: "deletedTyping"
            Layout.fillWidth: true
            visible: text !== ""
            compact: true
            icon: "alert-triangle"
            text: HeldTyping.deletedMessage

            VButton {
                objectName: "copyDeletedTyping"
                text: "Copy the text"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: HeldTyping.copyDeleted()
            }
            VButton {
                objectName: "dismissDeletedTyping"
                text: "Dismiss"
                variant: "ghost"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: HeldTyping.dismissDeleted()
            }
        }

        VCallout {
            objectName: "libraryImportBanner"
            Layout.fillWidth: true
            readonly property bool warns: !bannersStrip.libraryImportRunning && bannersStrip.libraryImportNeedsLook
            visible: bannersStrip.libraryImportRunning || bannersStrip.libraryImportOutcome !== ""
            compact: true
            tone: warns ? "warning" : "neutral"
            icon: warns ? "alert-triangle" : "folder"
            text: bannersStrip.libraryImportRunning ? "Importing a library…" : bannersStrip.libraryImportOutcome

            VButton {
                objectName: "libraryImportDetails"
                text: bannersStrip.libraryImportRunning ? "Show" : "Details"
                variant: "ghost"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: {
                    bannersStrip.libraryImportOutcome = ""
                    bannersStrip.libraryImportDetailsRequested()
                }
            }
            VButton {
                objectName: "libraryImportOk"
                text: "OK"
                variant: "secondary"
                compact: true
                visible: !bannersStrip.libraryImportRunning && !bannersStrip.libraryImportNeedsLook
                focusPolicy: Qt.NoFocus
                onClicked: bannersStrip.libraryImportOutcome = ""
            }
        }

        VCallout {
            id: slideExportBanner
            objectName: "slideExportBanner"
            Layout.fillWidth: true
            visible: bannersStrip.slideExportHidden
            compact: true
            // If the export stopped or left something out, the operator has to see its report, so only Details
            // clears the banner. Otherwise nothing went wrong.
            readonly property bool needsLook: !SlideExporter.running
                                              && (SlideExporter.status !== SlideExporter.Done || SlideExporter.hasProblems)
            tone: needsLook ? "warning" : "neutral"
            icon: needsLook ? "alert-triangle" : "folder"
            text: SlideExporter.running ? SlideExporter.title + ": " + SlideExporter.report
                  : SlideExporter.status === SlideExporter.Done && needsLook
                    ? "Slides exported, but some things aren't in the pictures. See Details."
                  : needsLook ? SlideExporter.title + ". See Details." : SlideExporter.title + "."

            VButton {
                objectName: "slideExportDetails"
                text: SlideExporter.running ? "Show" : "Details"
                variant: "ghost"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: bannersStrip.slideExportDetailsRequested()
            }
            VButton {
                objectName: "slideExportOk"
                text: "OK"
                variant: "secondary"
                compact: true
                visible: !SlideExporter.running && !slideExportBanner.needsLook
                focusPolicy: Qt.NoFocus
                onClicked: bannersStrip.slideExportDismissed()
            }
        }

        // Background failure or missing-file alert: always visible even when the right rail is collapsed.
        VCallout {
            objectName: "backgroundAlert"
            Layout.fillWidth: true
            visible: text !== ""
            compact: true
            icon: "alert-triangle"
            text: bannersStrip.backgroundAlertMessage
        }

        // A test pattern (#426) hides what's live on the outputs it covers, so tell the operator it's up.
        VCallout {
            objectName: "testPatternBanner"
            Layout.fillWidth: true
            visible: text !== ""
            compact: true
            icon: "monitor"
            text: TestPattern.status

            VButton {
                objectName: "testPatternStop"
                text: "Stop"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: TestPattern.stop()
            }
        }

        // The audience sees the performance statistics (#425), so they mustn't stay on by accident.
        VCallout {
            objectName: "performanceStatsBanner"
            Layout.fillWidth: true
            visible: PerformanceStats.on
            compact: true
            icon: "monitor"
            text: "Performance statistics are on every output. The audience sees them too."

            VButton {
                objectName: "performanceStatsOff"
                text: "Turn Off"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: PerformanceStats.on = false
            }
        }

        // Identical displays warning: stays visible even when the right rail is collapsed.
        VCallout {
            objectName: "identicalDisplays"
            Layout.fillWidth: true
            visible: OutputController.identicalDisplays.length > 0
            compact: true
            icon: "alert-triangle"
            text: "Identical displays (" + OutputController.identicalDisplays.join(", ")
                  + ") are told apart by position. Check each output is on the right one."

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

        // An output whose chosen display can't be used isn't showing (#261): the operator may not
        // see that from here, so say so, with the way to fix it.
        VCallout {
            objectName: "outputsWaiting"
            Layout.fillWidth: true
            visible: OutputController.missingOutputs.length > 0
            compact: true
            icon: "monitor"
            text: OutputController.missingOutputs
                .map(m => OutputController.role(m.role).title + " isn't showing: " + m.reason + ".")
                .join(" ")

            VButton {
                objectName: "outputsWaitingDisplays"
                text: "Displays…"
                variant: "secondary"
                compact: true
                focusPolicy: Qt.NoFocus
                onClicked: bannersStrip.displaySettingsRequested()
            }
        }

        // Display reconnect settling banner: stays visible even when the right rail is collapsed.
        VCallout {
            objectName: "displaysSettling"
            Layout.fillWidth: true
            visible: OutputController.settling
            compact: true
            icon: "refresh-cw"
            text: "Displays are reconnecting…"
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
