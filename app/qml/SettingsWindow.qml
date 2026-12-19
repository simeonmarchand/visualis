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
    // Keeps the window at least as wide as its tabs (#350).
    minimumWidth: Math.max(560, tabs.implicitWidth + Theme.lg * 2)
    minimumHeight: 420
    color: Theme.bgWindow
    // Its own window, not one tied to the operator window: either can be in front.
    transientParent: null
    // Settings opens over it, never on a display an output may now cover (outputs sit above the
    // menu bar).
    property Window operatorWindow
    // Going back to the operator window ends MIDI learn mode (#382), so a Learn left on behind it
    // can't take a live cue. Switching to Ableton to send the cue doesn't end it.
    Connections {
        target: settingsWindow.operatorWindow
        function onActiveChanged() {
            if (settingsWindow.operatorWindow.active)
                InputMappings.cancelLearn()
        }
    }

    // Each time the window opens, as the dialogs did on opening; not on picking a tab, which
    // would empty what's being typed.
    onVisibleChanged: {
        if (!visible)
            return
        planningCenterPane.shown()
        biblesPane.shown()
    }

    // Brings Settings to the front: at the tab named, e.g. "Displays" from the output pill or a
    // display banner, or at the one last shown.
    function bringToFront(tab: string) {
        if (tab !== "") {
            const index = tabs.model.indexOf(tab)
            console.assert(index >= 0, "no Settings tab " + tab)
            if (index >= 0)
                tabs.currentIndex = index
        }
        // Left where it is when it's already up on the operator's screen. A hidden one may have
        // been moved by a hotplug, so it opens over the operator window. Screens are compared by
        // position: each read of `screen` is a new object, and identical displays share a name.
        const onOperatorScreen = visible && operatorWindow
            && screen.virtualX === operatorWindow.screen.virtualX && screen.virtualY === operatorWindow.screen.virtualY
        if (operatorWindow && !onOperatorScreen) {
            screen = operatorWindow.screen
            x = operatorWindow.x + (operatorWindow.width - width) / 2
            y = operatorWindow.y + (operatorWindow.height - height) / 2
        }
        show()
        raise()
        requestActivate()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.lg
        spacing: Theme.lg

        VSegmentedControl {
            id: tabs
            objectName: "settingsTabs"
            Layout.alignment: Qt.AlignHCenter
            model: ["Planning Center", "Bibles", "Displays", "MIDI", "Mappings", "Groups", "General", "Backup"]
            segmentFocusPolicy: Qt.NoFocus
            onActivated: index => currentIndex = index
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex

            // Only the tab in front is enabled, so a field on the other can't keep the keys: typing
            // or Return there would act where no one can see it.
            PlanningCenterPane {
                id: planningCenterPane
                enabled: StackLayout.isCurrentItem
            }
            BiblesPane {
                id: biblesPane
                enabled: StackLayout.isCurrentItem
            }
            DisplaysPane {
                enabled: StackLayout.isCurrentItem
            }
            MidiPane {
                enabled: StackLayout.isCurrentItem
            }
            MappingsPane {
                enabled: StackLayout.isCurrentItem
            }
            GroupsPane {
                enabled: StackLayout.isCurrentItem
            }
            GeneralPane {
                enabled: StackLayout.isCurrentItem
            }
            BackupPane {
                enabled: StackLayout.isCurrentItem
            }
        }
    }
}
