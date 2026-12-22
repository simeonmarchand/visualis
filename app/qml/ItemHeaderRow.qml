pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// One service item's header in Show mode's whole-service grid (#156): collapse, title, slide
// count, LIVE when it's on screen, inline Arrangements bar (#189), and Edit… for a song, a
// reading (#206), or a text item (#507). A header has a color and a settings menu (#412).
Item {
    id: header

    // ServiceGridModel's roles for a header row.
    required property int itemIndex
    required property var item
    required property bool collapsed
    required property int slideCount
    required property int liveSlideCount
    property bool live: false
    property string serviceId: ""
    property bool arrangementsOpen: false

    signal editRequested(string songId)
    signal readingEditRequested(string itemId)
    signal textEditRequested(string itemId)
    signal arrangementsToggled(string itemId)
    signal focusRestored()
    signal settingsRequested(string itemId, Item button)

    readonly property string itemId: item.id ?? ""
    readonly property string songId: item.songId ?? ""
    readonly property string itemArrangementId: item.arrangementId ?? ""
    readonly property bool hasCustomSequence: !!(item.hasCustomSequence)
    readonly property bool isHeader: item.kind === "header"
    readonly property bool isReading: item.kind === "scripture"
    readonly property bool isText: item.kind === "text"
    readonly property string fill: isHeader ? (item.color ?? "") : ""
    readonly property bool filled: fill !== ""
    readonly property color textOnFill: filled ? Theme.textOn(fill) : Theme.textSecondary
    // On a narrow pane the buttons show only their icons, so the title still has room (#568).
    readonly property bool narrow: width < 480

    // The space keeps the bars of collapsed items apart.
    implicitHeight: headerCol.implicitHeight + Theme.xs
    height: implicitHeight

    ColumnLayout {
        id: headerCol
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        spacing: 0

        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 36

            Rectangle {
                objectName: "gridHeaderFill" + header.itemIndex
                anchors.fill: parent
                // A service header with no color is a shade lighter than an item's bar, so it still
                // stands out more (#568).
                color: header.filled ? header.fill : header.isHeader ? Theme.bgSurfaceHover : Theme.bgSurface
                topLeftRadius: Theme.radiusSm
                topRightRadius: Theme.radiusSm
                // Square where the Arrangements bar joins it.
                bottomLeftRadius: serviceArrangementBar.open ? 0 : Theme.radiusSm
                bottomRightRadius: bottomLeftRadius
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: Theme.xs
                anchors.rightMargin: Theme.md
                spacing: Theme.sm

                VIconButton {
                    objectName: "gridCollapse" + header.itemIndex
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    iconSize: 14
                    iconName: header.collapsed ? "chevron-right" : "chevron-down"
                    tooltipText: header.collapsed ? "Show its slides" : "Hide its slides"
                    focusPolicy: Qt.NoFocus
                    visible: header.slideCount > 0
                    onClicked: ServiceList.setCollapsed(header.itemId, !header.collapsed)
                }

                Text {
                    objectName: "gridHeaderTitle" + header.itemIndex
                    Layout.fillWidth: true
                    Layout.leftMargin: header.slideCount > 0 ? 0 : 24 + Theme.sm
                    text: header.item.title ?? ""
                    font: header.isHeader ? Theme.fontSection : Theme.fontBodyMedium
                    color: header.isHeader ? header.textOnFill : Theme.textPrimary
                    elide: Text.ElideRight
                }

                // Its song or presentation was deleted from the library, so it shows nothing (#528).
                VBadge {
                    objectName: "gridHeaderMissing" + header.itemIndex
                    visible: (header.item.missing ?? "") !== ""
                    tone: "danger"
                    text: "Not in library"
                }
                VBadge {
                    visible: header.live
                    tone: "live"
                    filled: true
                    text: "LIVE"
                }

                // Counts the slides that can go live, as the tiles are numbered, and notes the
                // disabled ones the grid lists too (#533).
                Text {
                    objectName: "slideCount"
                    readonly property int off: header.slideCount - header.liveSlideCount
                    visible: header.slideCount > 0
                    text: (header.liveSlideCount === 1 ? "1 slide" : header.liveSlideCount + " slides")
                          + (off > 0 ? " · " + off + " off" : "")
                    font: Theme.fontCaption
                    color: Theme.textSecondary
                }

                VButton {
                    id: arrangementsButton
                    objectName: "gridArrangements" + header.itemIndex
                    visible: header.songId !== ""
                    text: header.narrow ? "" : "Arrangements"
                    variant: header.arrangementsOpen ? "secondary" : "ghost"
                    compact: true
                    iconName: "layers"
                    focusPolicy: Qt.NoFocus
                    onClicked: header.arrangementsToggled(header.itemId)
                    VTooltip {
                        visible: header.narrow && arrangementsButton.hovered
                        text: "Arrangements"
                    }
                }

                VButton {
                    id: editButton
                    objectName: "gridEdit" + header.itemIndex
                    visible: header.songId !== "" || header.isReading || header.isText
                    text: header.narrow ? "" : "Edit…"
                    variant: "ghost"
                    compact: true
                    iconName: "edit"
                    focusPolicy: Qt.NoFocus
                    onClicked: {
                        if (header.isReading)
                            header.readingEditRequested(header.itemId)
                        else if (header.isText)
                            header.textEditRequested(header.itemId)
                        else
                            header.editRequested(header.songId)
                    }
                    VTooltip {
                        visible: header.narrow && editButton.hovered
                        text: "Edit…"
                    }
                }

                VIconButton {
                    id: settingsButton
                    objectName: "gridHeaderSettings" + header.itemIndex
                    visible: header.isHeader
                    Layout.preferredWidth: 24
                    Layout.preferredHeight: 24
                    iconSize: 14
                    iconName: "settings"
                    tooltipText: "Header settings"
                    focusPolicy: Qt.NoFocus
                    restIconColor: header.textOnFill
                    onClicked: header.settingsRequested(header.itemId, settingsButton)
                }
            }

            // Parts the header from the open Arrangements bar, which has the same fill.
            Rectangle {
                visible: serviceArrangementBar.open
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: Theme.borderSubtle
            }
        }

        ArrangementBar {
            id: serviceArrangementBar
            objectName: "serviceArrangementBar" + header.itemIndex
            Layout.fillWidth: true
            songId: header.songId
            serviceId: header.serviceId
            itemId: header.itemId
            itemArrangementId: header.itemArrangementId
            hasCustomSequence: header.hasCustomSequence
            open: header.arrangementsOpen && header.songId !== ""
            onFocusRestored: header.focusRestored()
        }
    }
}
