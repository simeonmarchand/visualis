pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts

// Compact semantic status / group / metadata pill (spec §5).
Rectangle {
    id: root

    property string text: ""
    // "neutral" | "accent" | "live" | "next" | "danger" | "warning" | "success" | "custom"
    property string tone: "neutral"
    // The default grey is too faint for unfilled text (about 2.7:1 on its own tint). For a badge
    // on a group with no color, set filled, which draws light text on the grey.
    property color customColor: Theme.groupNone
    property bool showDot: false
    property string iconName: ""   // before the text, or "" for none
    property bool filled: false
    property bool monospace: false

    readonly property color semanticColor: {
        switch (tone) {
        case "accent": return Theme.accent
        case "live": return Theme.live
        case "next": return Theme.next
        case "danger": return Theme.danger
        case "warning": return Theme.warning
        case "success": return Theme.success
        case "custom": return customColor
        default:
            if (tone !== "neutral")
                console.warn(`VBadge: unknown tone "${tone}"`)
            return Theme.textSecondary
        }
    }

    readonly property color mutedFill: {
        switch (tone) {
        case "accent": return Theme.accentMuted
        case "live": return Theme.liveMuted
        case "next": return Theme.nextMuted
        case "danger": return Theme.dangerMuted
        case "warning": return Theme.warningMuted
        case "success": return Theme.successMuted
        case "custom": return Qt.rgba(customColor.r, customColor.g, customColor.b, 0.18)
        default: return Theme.bgSurface
        }
    }

    // Text and dot color.
    readonly property color foregroundColor: {
        if (!filled)
            return tone === "neutral" ? Theme.textSecondary : semanticColor
        return Theme.textOn(semanticColor)
    }

    readonly property color outlineColor: {
        if (filled)
            return "transparent"
        if (tone === "neutral")
            return Theme.borderDefault
        return Qt.rgba(semanticColor.r, semanticColor.g, semanticColor.b, 0.35)
    }

    implicitHeight: 20
    implicitWidth: contentRow.implicitWidth + Theme.sm * 2
    radius: Theme.radiusPill
    color: filled ? semanticColor : mutedFill
    border.width: 1
    border.color: outlineColor

    RowLayout {
        id: contentRow
        anchors.centerIn: parent
        spacing: Theme.xs + 1

        Rectangle {
            visible: root.showDot
            Layout.preferredWidth: 6
            Layout.preferredHeight: 6
            radius: Theme.radiusPill
            color: root.foregroundColor
        }

        VIcon {
            visible: root.iconName !== ""
            name: root.iconName
            size: 11
            color: root.foregroundColor
        }

        Text {
            visible: root.text !== ""
            text: root.text
            font: root.monospace ? Theme.fontMonoCaption : Theme.fontCaption
            color: root.foregroundColor
        }
    }
}
