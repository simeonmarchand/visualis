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

    signal serviceMenuRequested(string serviceId)
    signal newServiceRequested()
    signal serviceClicked(string serviceId)
    signal serviceDeleteRequested(string serviceId, string title)

    // A right-click or "…" doesn't press the row, so its menu leaves the filter here.
    onServiceMenuRequested: sources.forceActiveFocus()

    component SourceRow: AbstractButton {
        id: sourceRow
        property string iconName: ""
        property bool current: false
        // Badges and buttons at the row's end.
        default property alias trailing: trailingRow.data

        // Declared as a property because the row's children go to its trailing end.
        readonly property DeleteTarget deleteTarget: DeleteTarget {
            parent: sourceRow
            anchors.fill: parent
            key: sourceRow.deleteKey
            onRequested: sourceRow.deleteRequested()
        }
        property string deleteKey: ""   // DeleteTarget's key

        signal rightClicked()
        signal deleteRequested()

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

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: sourceRow.rightClicked()
            }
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
                onClicked: sources.newServiceRequested()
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
                onClicked: {
                    sources.serviceClicked(serviceRow.serviceId)
                    DeleteKey.pick(serviceRow.deleteTarget)
                }
                onRightClicked: sources.serviceMenuRequested(serviceRow.serviceId)
                deleteKey: "service:" + serviceId
                onDeleteRequested: sources.serviceDeleteRequested(serviceId, modelData.title)

                VBadge {
                    visible: serviceRow.isLive
                    text: "LIVE"
                    tone: "live"
                    filled: true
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
                    onClicked: sources.serviceMenuRequested(serviceRow.serviceId)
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
