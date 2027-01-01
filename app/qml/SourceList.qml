pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The sidebar's Services tab (#157, #263), which lists every service. The sidebar opens a
// service when it's clicked. A service's menu, opened by right-click or "…", belongs to
// ServicePane, because the dialogs it opens live there.
Rectangle {
    id: sources
    color: Theme.bgPanel

    // The service whose item is on screen (#163): stays on the live service while another
    // is viewed.
    readonly property string liveServiceId: LiveState.liveServiceId

    // ServicePane.serviceMenuFor.
    required property var menuFor
    required property ItemActions actions
    signal serviceClicked(string serviceId)
    signal serviceDeleteRequested(string serviceId, string title)

    function serviceMenu(serviceId: string): VMenu {
        sources.forceActiveFocus()   // a right-click or "…" doesn't press the row, so its menu leaves the filter here
        return sources.menuFor(serviceId)
    }

    // The menu of the + button and the empty space.
    NewServiceMenu {
        id: newServiceMenu
        objectName: "newServiceMenu"
        actions: sources.actions
    }

    component SourceRow: AbstractButton {
        id: sourceRow
        property string iconName: ""
        property bool current: false
        // Badges and buttons at the row's end.
        default property alias trailing: trailingRow.data

        // Out of the filter, so the keys drive the output again, as a click on a song does.
        onPressed: sources.forceActiveFocus()

        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        opacity: enabled ? 1.0 : Theme.disabledOpacity
        implicitHeight: 28
        leftPadding: Theme.sm + Theme.xs
        rightPadding: Theme.sm + Theme.xs
        topPadding: 0
        bottomPadding: 0

        background: VListRowBackground {
            anchors.fill: parent
            anchors.leftMargin: Theme.xs
            anchors.rightMargin: Theme.xs
            selected: sourceRow.current
            down: sourceRow.down
            hovered: sourceRow.hovered
        }

        contentItem: RowLayout {
            spacing: Theme.xs + 3

            VIcon {
                objectName: "sourceRowIcon"
                name: sourceRow.iconName
                size: 13
                color: sourceRow.current ? Theme.accent : (sourceRow.hovered ? Theme.textSecondary : Theme.textTertiary)
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                Layout.fillWidth: true
                text: sourceRow.text
                font: sourceRow.current ? Theme.fontBodyMedium : Theme.fontBody
                color: !sourceRow.enabled ? Theme.textTertiary
                     : (sourceRow.current || sourceRow.hovered ? Theme.textPrimary : Theme.textSecondary)
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }

            RowLayout {
                id: trailingRow
                spacing: Theme.xs
                Layout.alignment: Qt.AlignVCenter
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        VSectionHeader {
            Layout.fillWidth: true
            title: "Services"
            showBottomBorder: false

            VIconButton {
                objectName: "newService"
                iconName: "plus"
                compact: true
                focusPolicy: Qt.NoFocus
                enabled: SongLibrary.error === ""
                tooltipText: "New or imported service"
                onClicked: newServiceMenu.popup()
            }
        }

        ListView {
            id: serviceList
            objectName: "serviceRows"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: ServiceList.services
            ScrollBar.vertical: VScrollBar {}

            delegate: SourceRow {
                id: serviceRow
                required property var modelData
                required property int index
                readonly property string serviceId: modelData.id
                readonly property bool isOpen: serviceId === ServiceList.openId
                readonly property bool isLive: serviceId === sources.liveServiceId

                objectName: "serviceRow" + index
                width: ListView.view.width
                text: modelData.title
                // Planning Center services get their own icon because a re-import can update them (#413).
                iconName: modelData.imported ? "cloud-download" : "list"
                Accessible.description: modelData.imported ? "From Planning Center" : ""
                current: isOpen
                enabled: SongLibrary.error === ""
                onClicked: sources.serviceClicked(serviceRow.serviceId)
                // These are in `data` because the default property puts children at the row's trailing end.
                data: [
                    // The sidebar's Back button picks it (#557).
                    DeleteTarget {
                        anchors.fill: parent
                        key: "service:" + serviceRow.serviceId
                        onRequested: sources.serviceDeleteRequested(serviceRow.serviceId, serviceRow.modelData.title)
                    },
                    MenuTarget {
                        anchors.fill: parent
                        key: "service:" + serviceRow.serviceId
                        markSideInset: Theme.xs
                        menuFor: () => sources.serviceMenu(serviceRow.serviceId)
                    }
                ]

                LiveBadge {
                    objectName: "serviceLiveBadge"
                    visible: serviceRow.isLive
                }

                VIconButton {
                    objectName: "serviceRowMenu" + serviceRow.index
                    visible: serviceRow.hovered || serviceRow.isOpen
                    iconName: "more-horizontal"
                    iconSize: 14
                    compact: true
                    focusPolicy: Qt.NoFocus
                    implicitWidth: 20
                    implicitHeight: 20
                    tooltipText: "Service options"
                    onClicked: sources.serviceMenu(serviceRow.serviceId).popup()
                }
            }

            // This is behind the rows, so it covers only the empty space.
            MenuTarget {
                parent: serviceList
                anchors.fill: parent
                z: -1
                key: "space:services"
                menuFor: () => {
                    sources.forceActiveFocus()
                    return newServiceMenu
                }
            }

            Label {
                anchors.centerIn: parent
                width: Math.max(0, parent.width - Theme.xl)
                visible: serviceList.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                font: Theme.fontCaption
                color: Theme.textSecondary
                text: "No services yet."
            }
        }
    }
}
