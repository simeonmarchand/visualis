pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A tinted, bordered box with an icon and a message. The banners above the panes and the warnings
// in dialogs use it. If you cap its height, for example with Layout.maximumHeight, a long message scrolls.
// Items declared inside it, such as buttons, go after the message.
Rectangle {
    id: root

    // One of "warning", "danger", "live" or "neutral".
    property string tone: "warning"
    property string icon: ""   // a VIcon name; none when empty
    property string text: ""
    // When true, the callout uses banner padding and a smaller icon. When false, it's sized for a dialog.
    property bool compact: false
    property font font: Theme.fontBody
    property bool singleLine: false   // elides the message instead of wrapping it
    default property alias actions: actionRow.data
    // The width that fits the message on one line. This isn't the implicitWidth, because a long message
    // would then widen its dialog instead of wrapping.
    readonly property real oneLineWidth: Math.ceil(content.implicitWidth) + scroll.anchors.leftMargin + scroll.anchors.rightMargin

    readonly property var colors: {
        switch (tone) {
        case "warning": return { accent: Theme.warning, fill: Theme.warningMuted, border: Theme.warningBorder, text: Theme.textPrimary }
        case "danger": return { accent: Theme.danger, fill: Theme.dangerMuted, border: Theme.dangerBorder, text: Theme.textPrimary }
        case "live": return { accent: Theme.live, fill: Theme.liveMuted, border: Theme.liveBorder, text: Theme.textPrimary }
        default:
            if (tone !== "neutral")
                console.warn(`VCallout: unknown tone "${tone}"`)
            return { accent: Theme.textSecondary, fill: Theme.bgPanel, border: Theme.borderSubtle, text: Theme.textSecondary }
        }
    }

    implicitHeight: content.implicitHeight + scroll.anchors.topMargin + scroll.anchors.bottomMargin
    radius: compact ? Theme.radiusSm : Theme.radiusMd
    color: colors.fill
    border.width: 1
    border.color: colors.border

    ScrollView {
        id: scroll
        anchors.fill: parent
        anchors.leftMargin: root.compact ? Theme.sm + 2 : Theme.md
        anchors.rightMargin: anchors.leftMargin
        anchors.topMargin: root.compact ? Theme.xs : Theme.md
        anchors.bottomMargin: anchors.topMargin
        // A callout whose message fits doesn't take wheel events. They reach the item it sits in,
        // such as a scrolling pane.
        wheelEnabled: flick.interactive
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ScrollBar.vertical: VScrollBar {}

        Flickable {
            id: flick
            clip: true
            contentWidth: width
            contentHeight: content.implicitHeight
            interactive: contentHeight > height

            RowLayout {
                id: content
                width: scroll.availableWidth
                spacing: Theme.sm

                VIcon {
                    objectName: "calloutIcon"
                    visible: root.icon !== ""
                    name: root.icon
                    size: root.compact ? 14 : 16
                    color: root.colors.accent
                    // Buttons make the row taller than a line of text. Without visible buttons, the icon
                    // stays beside the first line of a message that wraps.
                    Layout.alignment: actionRow.implicitWidth > 0 ? Qt.AlignVCenter : Qt.AlignTop
                    Layout.topMargin: actionRow.implicitWidth > 0 ? 0 : 1
                }

                Label {
                    objectName: "calloutText"
                    Layout.fillWidth: true
                    text: root.text
                    font: root.font
                    color: root.colors.text
                    wrapMode: root.singleLine ? Text.NoWrap : Text.Wrap
                    elide: root.singleLine ? Text.ElideRight : Text.ElideNone
                }

                RowLayout {
                    id: actionRow
                    visible: children.length > 0
                    spacing: Theme.sm
                }
            }
        }
    }

    CopyTarget {
        anchors.fill: parent
        text: root.text
        markRadius: root.radius
    }
}
