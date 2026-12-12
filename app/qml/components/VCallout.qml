pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A tinted, bordered box with an icon and a message: the banners above the panes and the warnings
// in dialogs. Buttons declared inside it go after the message. Cap its height (for example with
// Layout.maximumHeight) and a long message scrolls.
Rectangle {
    id: root

    // "warning" | "danger" | "live" | "neutral"
    property string tone: "warning"
    property string icon: ""   // a VIcon name; none when empty
    property string text: ""
    // A banner: tighter padding and a smaller icon centred on the message. Otherwise it's sized
    // for a dialog, with the icon beside the message's first line.
    property bool compact: false
    property font font: Theme.fontBody
    property int elide: Text.ElideNone   // anything else keeps the message to one line
    default property alias actions: actionRow.data

    readonly property color toneColor: {
        switch (tone) {
        case "warning": return Theme.warning
        case "danger": return Theme.danger
        case "live": return Theme.live
        default:
            if (tone !== "neutral")
                console.warn(`VCallout: unknown tone "${tone}"`)
            return Theme.textSecondary
        }
    }

    implicitHeight: content.implicitHeight + scroll.anchors.topMargin + scroll.anchors.bottomMargin
    radius: compact ? Theme.radiusSm : Theme.radiusMd
    color: {
        switch (tone) {
        case "warning": return Theme.warningMuted
        case "danger": return Theme.dangerMuted
        case "live": return Theme.liveMuted
        default: return Theme.bgPanel
        }
    }
    border.width: 1
    border.color: {
        switch (tone) {
        case "warning": return Theme.warningBorder
        case "danger": return Theme.dangerBorder
        case "live": return Theme.liveBorder
        default: return Theme.borderSubtle
        }
    }

    ScrollView {
        id: scroll
        anchors.fill: parent
        anchors.leftMargin: root.compact ? Theme.sm + 2 : Theme.md
        // A compact button brings its own padding.
        anchors.rightMargin: !root.compact ? Theme.md : actionRow.children.length > 0 ? Theme.sm : Theme.sm + 2
        anchors.topMargin: root.compact ? Theme.xs : Theme.md
        anchors.bottomMargin: anchors.topMargin
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: VScrollBar {}

        RowLayout {
            id: content
            width: scroll.availableWidth
            spacing: Theme.sm

            VIcon {
                objectName: "calloutIcon"
                visible: root.icon !== ""
                name: root.icon
                size: root.compact ? 14 : 16
                color: root.toneColor
                Layout.alignment: root.compact ? Qt.AlignVCenter : Qt.AlignTop
                Layout.topMargin: root.compact ? 0 : 1
            }

            Label {
                objectName: "calloutText"
                Layout.fillWidth: true
                text: root.text
                font: root.font
                color: root.tone === "neutral" ? Theme.textSecondary : Theme.textPrimary
                wrapMode: root.elide === Text.ElideNone ? Text.Wrap : Text.NoWrap
                elide: root.elide
            }

            RowLayout {
                id: actionRow
                visible: children.length > 0
                spacing: Theme.sm
            }
        }
    }
}
