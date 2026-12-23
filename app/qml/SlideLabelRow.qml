pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// The bar that names a slide. It shows the slide's number, its group's hot key and name, its slide
// label (#405), and a LIVE or NEXT badge. SlideTile shows it above the slide, and Show mode's text view
// shows it above the slide's text (#410).
RowLayout {
    id: label
    spacing: Theme.xs + 2

    property string groupLabel
    property string groupColor
    // 1-based. Hidden when 0.
    property int slideNumber: 0
    // The first slide of a song's group, where slideMaps sets groupStart, shows the letter that
    // jumps to the group with Shift (#429). The badge reads revision so it updates after an edit in
    // the Groups pane in Settings.
    property bool groupStart: false
    // The slide's own label as {id, name}, or {} for none.
    property var slideLabel: ({})
    property bool isCurrent: false
    property bool isNext: false
    // Whether the slide is in Show mode's selection of several slides (#567). The check shows beside a LIVE
    // or NEXT badge.
    property bool inSelection: false
    readonly property string hotKey: groupStart && GroupLibrary.revision >= 0 ? GroupLibrary.hotKeyFor(groupLabel) : ""

    // The width left for the group's name and the slide label. The layout gives each item a whole number of
    // pixels, so the widths are rounded up here too. Otherwise the group's name could lose its last letter.
    readonly property real nameSpace: [check, number, hotKeyBadge, liveBadge, nextBadge].reduce(
        (left, item) => item.visible ? left - Math.ceil(item.implicitWidth) - label.spacing : left, label.width - label.spacing)

    Rectangle {
        id: check
        objectName: "selectionCheck"
        visible: label.inSelection
        Layout.alignment: Qt.AlignVCenter
        implicitWidth: 16
        implicitHeight: 16
        radius: Theme.radiusPill
        color: Theme.accent

        VIcon {
            anchors.centerIn: parent
            name: "check"
            size: 11
            color: Theme.textOnAccent
        }
    }

    Text {
        id: number
        visible: label.slideNumber > 0
        text: String(label.slideNumber)
        font: Theme.fontMonoCaption
        color: Theme.textTertiary
        Layout.alignment: Qt.AlignVCenter
    }

    VBadge {
        id: hotKeyBadge
        objectName: "hotKeyBadge"
        visible: label.hotKey !== ""
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredHeight: 18
        tone: "custom"
        customColor: Theme.groupFill(label.groupColor)
        monospace: true
        text: label.hotKey
    }

    Text {
        id: groupName
        objectName: "groupName"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.alignment: Qt.AlignVCenter
        text: label.groupLabel
        font: Theme.fontCaption
        color: Theme.textPrimary
        elide: Text.ElideRight
    }

    // The group's name comes first: it keeps up to three quarters of the space, and the label takes the rest. In a
    // narrow tile the label shrinks to a mark in its color.
    SlideLabelChip {
        objectName: "slideLabelChip"
        slideLabel: label.slideLabel
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredHeight: 18
        Layout.preferredWidth: Math.max(8, Math.min(implicitWidth,
            Math.floor(label.nameSpace - Math.min(Math.ceil(groupName.implicitWidth), label.nameSpace * 0.75))))
    }

    VBadge {
        id: liveBadge
        objectName: "liveBadge"
        visible: label.isCurrent
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredHeight: 18
        tone: "live"
        filled: true
        text: "LIVE"
    }

    VBadge {
        id: nextBadge
        objectName: "nextBadge"
        visible: !label.isCurrent && label.isNext
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredHeight: 18
        tone: "next"
        text: "NEXT"
    }
}
