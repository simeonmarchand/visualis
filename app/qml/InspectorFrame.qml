pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The right inspector's frame in both editors (#554): a tab bar, the open tab's content, a drawer
// that opens above the footer, and the footer with the button back to Show mode. SlideInspector
// and TemplateInspector fill it in and decide what each tab shows.
Rectangle {
    id: frame
    color: Theme.bgPanel

    // As VSegmentedControl's `model`.
    property var tabs: []
    property int currentTab: 0

    property bool drawerExpanded: false
    property string drawerObjectName: ""
    property string drawerTitle: ""
    property bool drawerTitleItalic: false
    property string drawerCloseTooltip: "Close"

    default property alias content: contentSlot.data
    // Between the drawer's title and its close button.
    property alias drawerActions: drawerActionsSlot.data
    property alias drawerContent: drawerSlot.data
    // Left of the footer's Show button.
    property alias footerItems: footerSlot.data

    signal tabActivated(int index)
    signal drawerCloseRequested()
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

        Rectangle {
            objectName: frame.drawerObjectName
            Layout.fillWidth: true
            Layout.preferredHeight: frame.drawerExpanded ? 132 : 0
            visible: frame.drawerExpanded
            color: Theme.bgWindow

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: 1
                color: Theme.borderSubtle
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: 1
                anchors.leftMargin: Theme.md
                anchors.rightMargin: Theme.sm
                anchors.bottomMargin: Theme.sm
                spacing: Theme.xs

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: Theme.xs
                    spacing: Theme.xs

                    Label {
                        text: frame.drawerTitle
                        font.family: Theme.fontSection.family
                        font.pixelSize: Theme.fontSection.pixelSize
                        font.weight: Theme.fontSection.weight
                        font.italic: frame.drawerTitleItalic
                        color: Theme.textSecondary
                        Layout.fillWidth: true
                    }

                    RowLayout {
                        id: drawerActionsSlot
                        spacing: Theme.xs
                    }

                    VIconButton {
                        iconName: "x"
                        compact: true
                        focusPolicy: Qt.NoFocus
                        tooltipText: frame.drawerCloseTooltip
                        onClicked: frame.drawerCloseRequested()
                    }
                }

                Item {
                    id: drawerSlot
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                }
            }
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
