pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The left rail: the library (Songs | Media) above the service.
SplitView {
    id: leftRail
    orientation: Qt.Vertical

    property int libraryTab: 0        // 0 = Songs, 1 = Media
    readonly property bool dialogOpen: songList.dialogOpen || mediaPane.dialogOpen || servicePane.dialogOpen

    component LibraryTabButton: AbstractButton {
        id: tabBtn
        property string iconName: ""
        property bool activeTab: false

        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        implicitHeight: 26
        implicitWidth: tabContent.implicitWidth + Theme.md
        padding: 0

        contentItem: Item {
            implicitWidth: tabContent.implicitWidth
            implicitHeight: tabContent.implicitHeight

            RowLayout {
                id: tabContent
                anchors.centerIn: parent
                spacing: Theme.xs + 1

                VIcon {
                    visible: tabBtn.iconName !== ""
                    name: tabBtn.iconName
                    size: 13
                    color: tabBtn.activeTab ? Theme.textPrimary : (tabBtn.hovered ? Theme.textSecondary : Theme.textTertiary)
                    Layout.alignment: Qt.AlignVCenter
                }

                Text {
                    text: tabBtn.text
                    font: Theme.fontBodyMedium
                    color: tabBtn.activeTab || tabBtn.hovered ? Theme.textPrimary : Theme.textSecondary
                    Layout.alignment: Qt.AlignVCenter
                }
            }
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: tabBtn.activeTab ? Theme.bgSurfaceHover
                 : (tabBtn.down ? Theme.bgSurfacePressed
                 : (tabBtn.hovered ? Theme.bgSurface : "transparent"))
            border.width: tabBtn.activeTab ? 1 : 0
            border.color: tabBtn.activeTab ? Theme.borderDefault : "transparent"

            Behavior on color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }
        }
    }

    handle: VSplitHandle {
        splitOrientation: Qt.Vertical
    }

    // Top Pane — Library (Songs | Media)
    Rectangle {
        color: Theme.bgPanel
        SplitView.preferredHeight: 280
        SplitView.minimumHeight: 180

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Library header with Songs | Media tab strip
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 34
                color: Theme.bgPanel

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: Theme.sm
                    anchors.rightMargin: Theme.sm
                    spacing: Theme.xs

                    LibraryTabButton {
                        objectName: "songsTab"
                        text: "Songs"
                        iconName: "music"
                        activeTab: leftRail.libraryTab === 0
                        onClicked: leftRail.libraryTab = 0
                    }

                    LibraryTabButton {
                        objectName: "mediaTab"
                        text: "Media"
                        iconName: "image"
                        activeTab: leftRail.libraryTab === 1
                        onClicked: leftRail.libraryTab = 1
                    }

                    Item { Layout.fillWidth: true }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: Theme.borderSubtle
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: leftRail.libraryTab

                SongListPane {
                    id: songList
                }
                MediaPane {
                    id: mediaPane
                }
            }
        }
    }

    // Bottom Pane — Service
    Rectangle {
        color: Theme.bgPanel
        SplitView.fillHeight: true
        SplitView.minimumHeight: 220

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            VSectionHeader {
                Layout.fillWidth: true
                title: "Service"
                iconName: "list"
            }

            ServicePane {
                id: servicePane
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }
}
