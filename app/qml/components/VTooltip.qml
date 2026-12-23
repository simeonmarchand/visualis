pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Styled floating tooltip with optional right-aligned keyboard shortcut hint (spec §7).
ToolTip {
    id: control

    property string shortcutText: ""
    // Text wider than this wraps.
    property real maxTextWidth: Number.POSITIVE_INFINITY

    delay: 450
    timeout: 5000
    horizontalPadding: Theme.sm
    verticalPadding: Theme.xs + 1
    font: Theme.fontCaption

    contentItem: RowLayout {
        spacing: Theme.sm

        Text {
            Layout.maximumWidth: control.maxTextWidth
            text: control.text
            wrapMode: Text.Wrap
            font: control.font
            color: Theme.textPrimary
        }

        Text {
            visible: control.shortcutText !== ""
            text: control.shortcutText
            font: Theme.fontMonoCaption
            color: Theme.textTertiary
        }
    }

    background: Rectangle {
        color: Theme.bgElevated
        radius: Theme.radiusSm
        border.width: 1
        border.color: Theme.borderDefault
    }
}
