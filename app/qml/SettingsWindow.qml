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
        searchField.clear()
        planningCenterPane.shown()
        biblesPane.shown()
    }

    // Brings Settings to the front: at the tab named, e.g. "Displays" from the output pill or a
    // display banner, or at the one last shown.
    function bringToFront(tab: string) {
        if (tab !== "") {
            searchField.clear()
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

    function openSearchResult(tab: string) {
        searchField.clear()
        const index = tabs.model.indexOf(tab)
        if (index >= 0)
            tabs.currentIndex = index
    }

    Shortcut {
        objectName: "settingsSearchShortcut"
        sequences: [StandardKey.Find]
        context: Qt.WindowShortcut
        enabled: OpenDialogs.count === 0
        onActivated: {
            searchField.forceActiveFocus()
            searchField.selectAll()
        }
    }

    // Delete or Backspace removes the mapping last clicked in the Mappings pane (#557), as Main's
    // shortcut does for the operator window's lists.
    Shortcut {
        sequences: ["Del", "Backspace"]
        context: Qt.WindowShortcut
        autoRepeat: false
        enabled: settingsWindow.active && OpenDialogs.count === 0 && DeleteKey.window === settingsWindow
                 && !(settingsWindow.activeFocusItem instanceof TextInput)
                 && !(settingsWindow.activeFocusItem instanceof TextEdit)
        onActivated: DeleteKey.press()
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.lg
        spacing: Theme.md

        VSearchField {
            id: searchField
            objectName: "settingsSearch"
            Layout.fillWidth: true
            placeholderText: "Search settings…"
            onAccepted: {
                if (searchResultsContainer.matches.length > 0)
                    settingsWindow.openSearchResult(searchResultsContainer.matches[0].tab)
            }
            Keys.onEscapePressed: event => {
                if (text !== "") {
                    clear()
                    event.accepted = true
                } else {
                    event.accepted = false
                }
            }
        }

        VSegmentedControl {
            id: tabs
            objectName: "settingsTabs"
            Layout.alignment: Qt.AlignHCenter
            model: SettingsSearch.tabs
            segmentFocusPolicy: Qt.NoFocus
            onActivated: index => {
                searchField.clear()
                currentIndex = index
            }
        }

        // Search results replace the tab stack while a query is typed (#433).
        Item {
            id: searchResultsContainer
            Layout.fillWidth: true
            Layout.fillHeight: true
            readonly property bool searching: searchField.text.trim() !== ""
            readonly property var matches: searching ? SettingsSearch.search(searchField.text) : []
            visible: searching

            ListView {
                id: searchResultsList
                objectName: "settingsSearchResults"
                anchors.fill: parent
                visible: searchResultsContainer.searching && count > 0
                clip: true
                spacing: Theme.xs
                model: searchResultsContainer.matches
                boundsBehavior: Flickable.StopAtBounds
                ScrollBar.vertical: VScrollBar {}

                delegate: AbstractButton {
                    id: resultRow
                    required property var modelData
                    required property int index
                    objectName: "settingsSearchResult" + index
                    width: ListView.view.width
                    leftPadding: Theme.md
                    rightPadding: Theme.md
                    topPadding: Theme.sm
                    bottomPadding: Theme.sm
                    hoverEnabled: true
                    focusPolicy: Qt.NoFocus
                    onClicked: settingsWindow.openSearchResult(resultRow.modelData.tab)

                    background: VListRowBackground {
                        hovered: resultRow.hovered
                        down: resultRow.down
                    }

                    contentItem: RowLayout {
                        spacing: Theme.md

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2

                            Label {
                                Layout.fillWidth: true
                                text: resultRow.modelData.title
                                font: Theme.fontSection
                                color: Theme.textPrimary
                                elide: Text.ElideRight
                            }
                            Label {
                                Layout.fillWidth: true
                                text: resultRow.modelData.description
                                font: Theme.fontCaption
                                color: Theme.textSecondary
                                wrapMode: Text.WordWrap
                            }
                        }

                        VBadge {
                            text: resultRow.modelData.tab
                            tone: "neutral"
                        }
                    }
                }
            }

            Label {
                objectName: "settingsSearchEmpty"
                anchors.centerIn: parent
                visible: searchResultsContainer.searching && searchResultsList.count === 0
                text: "No matching settings."
                font: Theme.fontBody
                color: Theme.textTertiary
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: !searchResultsContainer.searching
            currentIndex: tabs.currentIndex

            // Only the tab in front is enabled, so a field on the other can't keep the keys: typing
            // or Return there would act where no one can see it.
            PlanningCenterPane {
                id: planningCenterPane
                enabled: !searchResultsContainer.searching && StackLayout.isCurrentItem
            }
            BiblesPane {
                id: biblesPane
                enabled: !searchResultsContainer.searching && StackLayout.isCurrentItem
            }
            DisplaysPane {
                enabled: !searchResultsContainer.searching && StackLayout.isCurrentItem
            }
            MidiPane {
                enabled: !searchResultsContainer.searching && StackLayout.isCurrentItem
            }
            MappingsPane {
                enabled: !searchResultsContainer.searching && StackLayout.isCurrentItem
            }
            GroupsPane {
                enabled: !searchResultsContainer.searching && StackLayout.isCurrentItem
            }
            GeneralPane {
                enabled: !searchResultsContainer.searching && StackLayout.isCurrentItem
            }
            BackupPane {
                enabled: !searchResultsContainer.searching && StackLayout.isCurrentItem
            }
        }
    }
}
