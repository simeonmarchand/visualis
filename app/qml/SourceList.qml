pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// The sidebar's sources (#157): the library's Songs and Media, then every service. Clicking a
// service opens it, as the old picker did; its menu (right-click or "…") is ServicePane's,
// where the dialogs it opens live.
Rectangle {
    id: sources
    color: Theme.bgPanel

    property int libraryTab: 0        // 0 = Songs, 1 = Media
    // The service whose item is on screen. Stopgap until #156's ServiceList.liveServiceId:
    // the open service while one of its items is live.
    readonly property string liveServiceId: LiveState.itemId !== ""
                                            && ServiceList.items.some(i => i.id === LiveState.itemId)
                                            ? ServiceList.openId : ""

    signal serviceMenuRequested(string serviceId)
    signal newServiceRequested()

    // A right-click or "…" doesn't press the row, so its menu leaves the filter here.
    onServiceMenuRequested: sources.forceActiveFocus()

    component SourceRow: AbstractButton {
        id: sourceRow
        property string iconName: ""
        property bool current: false
        // Badges and buttons at the row's end.
        default property alias trailing: trailingRow.data

        signal rightClicked()

        // Out of the filter, so the keys drive the output again, as a click on a song does.
        onPressed: sources.forceActiveFocus()

        hoverEnabled: true
        focusPolicy: Qt.NoFocus
        implicitHeight: 28
        leftPadding: Theme.sm + Theme.xs
        rightPadding: Theme.sm + Theme.xs
        topPadding: 0
        bottomPadding: 0

        background: Rectangle {
            anchors.fill: parent
            anchors.leftMargin: Theme.xs
            anchors.rightMargin: Theme.xs
            radius: Theme.radiusSm

            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: sourceRow.rightClicked()
            }

            color: sourceRow.current ? Theme.accentMuted
                 : (sourceRow.down ? Theme.bgSurfacePressed
                 : (sourceRow.hovered ? Theme.bgSurfaceHover : "transparent"))

            Behavior on color {
                ColorAnimation {
                    duration: Theme.durationFast
                    easing.type: Theme.easingType
                }
            }
        }

        contentItem: RowLayout {
            spacing: Theme.xs + 3

            VIcon {
                name: sourceRow.iconName
                size: 13
                color: sourceRow.current ? Theme.accent : (sourceRow.hovered ? Theme.textSecondary : Theme.textTertiary)
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                Layout.fillWidth: true
                text: sourceRow.text
                font: sourceRow.current ? Theme.fontBodyMedium : Theme.fontBody
                color: sourceRow.current || sourceRow.hovered ? Theme.textPrimary : Theme.textSecondary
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
            title: "Library"
            showBottomBorder: false
        }

        SourceRow {
            objectName: "songsTab"
            Layout.fillWidth: true
            text: "Songs"
            iconName: "music"
            current: sources.libraryTab === 0
            onClicked: sources.libraryTab = 0
        }

        SourceRow {
            objectName: "mediaTab"
            Layout.fillWidth: true
            text: "Media"
            iconName: "image"
            current: sources.libraryTab === 1
            onClicked: sources.libraryTab = 1
        }

        VSectionHeader {
            Layout.fillWidth: true
            Layout.topMargin: Theme.xs
            title: "Services"
            showBottomBorder: false

            VIconButton {
                objectName: "newService"
                iconName: "plus"
                compact: true
                focusPolicy: Qt.NoFocus
                enabled: SongLibrary.error === ""
                tooltipText: "New service"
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
                iconName: "list"
                current: isOpen
                enabled: SongLibrary.error === ""
                onClicked: ServiceList.openService(serviceRow.serviceId)
                onRightClicked: sources.serviceMenuRequested(serviceRow.serviceId)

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
