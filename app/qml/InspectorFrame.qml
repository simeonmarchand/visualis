pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The right inspector's frame in both editors (#554). It has a tab bar, the open tab's content, a
// drawer that opens above the footer, and the footer with the button back to Show mode.
// SlideInspector and TemplateInspector supply the content and decide what each tab shows.
Rectangle {
    id: frame
    color: Theme.bgPanel

    // This has the same format as VSegmentedControl's `model`.
    property var tabs: []
    property int currentTab: 0

    default property alias content: contentSlot.data
    // The InspectorDrawer above the footer.
    property alias drawer: drawerSlot.data
    // Items that go to the left of the footer's Show button.
    property alias footerItems: footerSlot.data

    signal tabActivated(int index)
    signal showRequested()

    // Left hairline border
    Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        width: 1
        color: Theme.borderSubtle
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.leftMargin: 1
        spacing: 0

        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 42
            color: Theme.bgWindow

            VSegmentedControl {
                objectName: "inspectorTabs"
                anchors.fill: parent
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.md
                anchors.topMargin: Theme.xs + 2
                anchors.bottomMargin: Theme.xs + 2
                compact: true
                segmentFocusPolicy: Qt.NoFocus
                model: frame.tabs
                currentIndex: frame.currentTab
                onActivated: index => frame.tabActivated(index)
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.borderSubtle
            }
        }

        Item {
            id: contentSlot
            Layout.fillWidth: true
            Layout.fillHeight: true
        }

        ColumnLayout {
            id: drawerSlot
            Layout.fillWidth: true
            Layout.fillHeight: false
            spacing: 0
        }

        // Pinned bottom footer bar with quick return to Show mode.
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 38
            color: Theme.bgWindow

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Theme.borderSubtle
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.sm
                anchors.rightMargin: Theme.sm
                spacing: Theme.xs + 2

                RowLayout {
                    id: footerSlot
                    Layout.fillWidth: true
                    spacing: Theme.xs + 2
                }

                VButton {
                    objectName: "editBackToShow"
                    text: "Show"
                    iconName: "show"
                    compact: true
                    onClicked: frame.showRequested()
                }
            }
        }
    }
}
