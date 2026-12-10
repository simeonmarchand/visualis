pragma Singleton
pragma ComponentBehavior: Bound
import QtQuick

// Central design tokens for the Visualis dark production UI (spec §3).
// Translucent colors use Qt.rgba() rather than 8-digit hex (#AARRGGBB).
QtObject {
    // Surfaces (§3.1)
    readonly property color bgWindow: "#121214"
    readonly property color bgPanel: "#1A1A1D"
    readonly property color bgSurface: "#232327"
    readonly property color bgSurfaceHover: "#2C2C31"
    readonly property color bgSurfacePressed: "#35353B"
    readonly property color bgElevated: "#2A2A2F"
    readonly property color canvasBlack: "#000000"
    readonly property color scrim: Qt.rgba(0, 0, 0, 0.45)

    // Borders & hairlines (§3.1)
    readonly property color borderSubtle: Qt.rgba(1, 1, 1, 0.07)
    readonly property color borderDefault: Qt.rgba(1, 1, 1, 0.12)
    readonly property color borderStrong: Qt.rgba(1, 1, 1, 0.20)
    readonly property color innerHighlight: Qt.rgba(1, 1, 1, 0.06)

    // Text hierarchy (§3.1)
    readonly property color textPrimary: "#F5F5F7"
    readonly property color textSecondary: "#98989F"
    readonly property color textTertiary: "#63636A"
    readonly property color textOnAccent: "#FFFFFF"

    // Semantic accents (§3.1)
    readonly property color accent: "#0A84FF"
    readonly property color accentHover: "#2997FF"
    readonly property color accentPressed: "#0071E3"
    readonly property color accentMuted: Qt.rgba(0.04, 0.52, 1.0, 0.18)

    readonly property color live: "#FF453A"
    readonly property color liveHover: "#FF6961"
    readonly property color livePressed: "#D9382E"
    readonly property color liveMuted: Qt.rgba(1.0, 0.27, 0.23, 0.18)

    readonly property color cued: "#FF9F0A"
    readonly property color cuedMuted: Qt.rgba(1.0, 0.62, 0.04, 0.18)

    readonly property color success: "#30D158"
    readonly property color successMuted: Qt.rgba(0.19, 0.82, 0.35, 0.18)

    // Group-tag colors for #266. They match defaultGroupColor() in core/song/lyricspaste.cpp.
    // Pre-Chorus also covers Refrain, Tag and Vamp. Misc covers Intro, Outro, Ending and the
    // instrumental kinds.
    readonly property color groupVerse: "#4A90E2"
    readonly property color groupChorus: "#E05263"
    readonly property color groupPreChorus: "#27AE60"
    readonly property color groupBridge: "#9B51E0"
    readonly property color groupMisc: "#E2A03F"
    // A group with no color is grey, so it doesn't look like an Intro (#293). Blank, an unknown
    // label and a transparent ProPresenter group have no color. Light label text on grey has a
    // 4.7:1 contrast ratio.
    readonly property color groupNone: "#636B78"
    readonly property color groupLabelText: "#ECEFF4"
    readonly property color groupLabelTextOnMisc: "#181A1F"

    // Returns the color to draw for a group whose stored color is `hex`, or `groupNone` when the
    // group has no color.
    function groupFill(hex: string): color {
        return hex !== "" ? hex : groupNone
    }

    // Text color for a group label on a solid group color. It is dark on the ochre Misc and light on the rest.
    function groupLabelTextOn(fill: color): color {
        return Qt.colorEqual(fill, groupMisc) ? groupLabelTextOnMisc : groupLabelText
    }

    // Typography scale (§3.3)
    readonly property int fontSizeTitle: 15
    readonly property int fontSizeSection: 11
    readonly property int fontSizeBody: 13
    readonly property int fontSizeCaption: 11
    readonly property real letterSpacingSection: 0.6

    // OpenType tabular numerals feature map for Text/Label elements.
    readonly property var tabularFeatures: ({ "tnum": 1 })

    readonly property font fontTitle: Qt.font({
        pixelSize: fontSizeTitle,
        weight: Font.DemiBold
    })
    readonly property font fontSection: Qt.font({
        pixelSize: fontSizeSection,
        weight: Font.Bold,
        capitalization: Font.AllUppercase,
        letterSpacing: letterSpacingSection
    })
    readonly property font fontBody: Qt.font({
        pixelSize: fontSizeBody,
        weight: Font.Normal
    })
    readonly property font fontBodyMedium: Qt.font({
        pixelSize: fontSizeBody,
        weight: Font.Medium
    })
    readonly property font fontCaption: Qt.font({
        pixelSize: fontSizeCaption,
        weight: Font.Medium
    })
    readonly property font fontMono: Qt.font({
        pixelSize: fontSizeBody,
        weight: Font.Normal,
        features: ({ "tnum": 1 })
    })
    readonly property font fontMonoCaption: Qt.font({
        pixelSize: fontSizeCaption,
        weight: Font.Medium,
        features: ({ "tnum": 1 })
    })

    // Spacing scale — 4px grid (§3.4)
    readonly property int xs: 4
    readonly property int sm: 8
    readonly property int md: 12
    readonly property int lg: 16
    readonly property int xl: 24

    // Corner radii (§3.4)
    readonly property int radiusSm: 5
    readonly property int radiusMd: 8
    readonly property int radiusLg: 12
    readonly property int radiusPill: 999

    // Motion (§3.4)
    readonly property int durationFast: 100
    readonly property int durationNormal: 180
    readonly property int easing: Easing.OutCubic
    readonly property int easingType: easing
}
