pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// The bar over a slide. It shows the slide's number, its group's hot key and name, its slide
// label (#405), and a LIVE (see LiveBadge) or NEXT badge. SlideTile shows the bar above the slide. Show mode's text view
// shows it above the slide's text (#410).
RowLayout {
    id: header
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

    Rectangle {
        objectName: "selectionCheck"
        visible: header.inSelection
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredWidth: 16
        Layout.preferredHeight: 16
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
        visible: header.slideNumber > 0
        text: String(header.slideNumber)
        font: Theme.fontMonoCaption
        color: Theme.textTertiary
        Layout.alignment: Qt.AlignVCenter
    }

    VBadge {
        objectName: "hotKeyBadge"
        visible: header.hotKey !== ""
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredHeight: 18
        tone: "custom"
        customColor: Theme.groupFill(header.groupColor)
        monospace: true
        text: header.hotKey
    }

    // The group's name and the slide label share the space that the other parts leave. The group's name
    // gets up to three quarters of that space, and the label gets the rest. In a narrow tile the label
    // shrinks to a mark in its color.
    RowLayout {
        id: names
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0   // whatever is left, however long the names are
        spacing: header.spacing

        Text {
            id: groupName
            objectName: "groupName"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.alignment: Qt.AlignVCenter
            text: header.groupLabel
            font: Theme.fontCaption
            color: Theme.textPrimary
            elide: Text.ElideRight
        }

        SlideLabelChip {
            readonly property real space: names.width - names.spacing
            objectName: "slideLabelChip"
            slideLabel: header.slideLabel
            Layout.alignment: Qt.AlignVCenter
            Layout.preferredHeight: 18
            Layout.preferredWidth: Math.max(8, Math.min(implicitWidth,
                Math.floor(space - Math.min(Math.ceil(groupName.implicitWidth), space * 0.75))))
        }
    }

    LiveBadge {
        objectName: "liveBadge"
        visible: header.isCurrent
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredHeight: 18
        // In the narrowest tile, CLEARED fits beside all the other marks only with less padding.
        Layout.preferredWidth: header.width < 160 ? implicitWidth - Theme.xs : implicitWidth
    }

    VBadge {
        visible: !header.isCurrent && header.isNext
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredHeight: 18
        tone: "next"
        text: "NEXT"
    }
}
