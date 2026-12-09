pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Settings (⌘,, #260): what's set up once and then left alone, out of the operator window.
// Nothing here changes the live output.
Window {
    id: settingsWindow
    objectName: "settingsWindow"
    title: "Settings"
    width: 680
    height: 560
    minimumWidth: 560
    minimumHeight: 420
    color: Theme.bgWindow
    // Its own window, not one tied to the operator window: either can be in front.
    transientParent: null

    // Each time the window opens, as the dialogs did on opening; not on picking a tab, which
    // would empty what's being typed.
    onVisibleChanged: {
        if (!visible)
            return
        planningCenterPane.shown()
        biblesPane.shown()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.lg
        spacing: Theme.lg

        VSegmentedControl {
            id: tabs
            objectName: "settingsTabs"
            Layout.alignment: Qt.AlignHCenter
            model: ["Planning Center", "Bibles"]
            segmentFocusPolicy: Qt.NoFocus
            onActivated: index => currentIndex = index
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex

            PlanningCenterPane { id: planningCenterPane }
            BiblesPane { id: biblesPane }
        }
    }
}
