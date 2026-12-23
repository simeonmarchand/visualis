pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// A slide's label shows its number, its group's hot key and name, and a LIVE or NEXT badge.
// SlideTile shows the label above the slide, and Show mode's text view shows it above the slide's
// text (#410).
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
    property bool isCurrent: false
    property bool isNext: false
    // Whether the slide is in Show mode's selection of several slides (#567). The check shows beside a LIVE
    // or NEXT badge.
    property bool inSelection: false
    readonly property string hotKey: groupStart && GroupLibrary.revision >= 0 ? GroupLibrary.hotKeyFor(groupLabel) : ""

    Rectangle {
        objectName: "selectionCheck"
        visible: label.inSelection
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
        visible: label.slideNumber > 0
        text: String(label.slideNumber)
        font: Theme.fontMonoCaption
        color: Theme.textTertiary
        Layout.alignment: Qt.AlignVCenter
    }

    VBadge {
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
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.alignment: Qt.AlignVCenter
        text: label.groupLabel
        font: Theme.fontCaption
        color: Theme.textPrimary
        elide: Text.ElideRight
    }

    VBadge {
        visible: label.isCurrent
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredHeight: 18
        tone: "live"
        filled: true
        text: "LIVE"
    }

    VBadge {
        visible: !label.isCurrent && label.isNext
        Layout.alignment: Qt.AlignVCenter
        Layout.preferredHeight: 18
        tone: "next"
        text: "NEXT"
    }
}
