pragma Singleton
pragma ComponentBehavior: Bound
import QtQuick

// Central design tokens for the Visualis dark production UI: the "Elevated Slate" spec (#265).
// Lighter surfaces sit in front: recessed < window < panel < surface < hover < pressed.
// Translucent colors use Qt.alpha() or Qt.rgba() rather than 8-digit hex (#AARRGGBB).
QtObject {
    // Surfaces
    readonly property color bgRecessed: "#181A1F"   // the output preview's well
    readonly property color bgWindow: "#20232A"
    readonly property color bgPanel: "#272B33"
    readonly property color bgSurface: "#313640"
    readonly property color bgSurfaceHover: "#3B414D"
    // The spec has no pressed or popup shade. Pressed takes one more step of the surface scale
    // (each step adds about 10,11,13 to R,G,B); a popup is a surface, outlined by borderSubtle.
    readonly property color bgSurfacePressed: "#454C5A"
    readonly property color bgElevated: bgSurface
    readonly property color canvasBlack: "#000000"
    readonly property color scrim: Qt.rgba(0, 0, 0, 0.45)

    // Borders: 1px lines, no shadows. Default and Strong step up from Subtle by 13,14,16 each.
    readonly property color borderSubtle: "#424857"
    readonly property color borderDefault: "#4F5667"
    readonly property color borderStrong: "#5C6477"
    readonly property color innerHighlight: Qt.rgba(1, 1, 1, 0.06)

    // Text hierarchy. Primary and secondary reach 4.5:1 on window, panel and surface.
    readonly property color textPrimary: "#ECEFF4"
    readonly property color textSecondary: "#A6B0C3"
    readonly property color textTertiary: "#6C7689"
    readonly property color textOnAccent: "#FFFFFF"
    // Text on the bright live, next and warning fills, where white is under 3:1.
    readonly property color textOnBright: "#181A1F"

    // Text on a solid `fill`: textOnAccent where white reaches 3:1 (WCAG for UI), otherwise
    // textOnBright. White's contrast is 1.05 / (L + 0.05), so that's relative luminance <= 0.3.
    function textOn(fill: color): color {
        const linear = c => c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4)
        const luminance = 0.2126 * linear(fill.r) + 0.7152 * linear(fill.g) + 0.0722 * linear(fill.b)
        return luminance <= 0.3 ? textOnAccent : textOnBright
    }
    // A disabled control: its text and icons in textTertiary, at this opacity.
    readonly property real disabledOpacity: 0.6

    // Selection, focus and primary actions. Never marks what's live.
    // Hover and pressed are the accent mixed 15% toward white and toward black.
    readonly property color accent: "#4C8BF5"
    readonly property color accentHover: "#679CF6"
    readonly property color accentPressed: "#4176D0"
    readonly property color accentMuted: Qt.alpha(accent, 0.15)

    // On the output. Never marks a selection.
    readonly property color live: "#FF7A2F"
    readonly property color liveGlow: Qt.alpha(live, 0.25)
    readonly property color liveGlowOuter: Qt.alpha(live, 0.125)   // the glow's fainter outer ring
    readonly property color liveMuted: Qt.alpha(live, 0.18)
    readonly property color liveBorder: Qt.alpha(live, 0.4)

    // The next slide, and the stage display in use.
    readonly property color next: "#2DD4BF"
    readonly property color nextMuted: Qt.alpha(next, 0.18)

    // Clear All, errors, missing media. Hover and pressed mix 15% toward white and black.
    readonly property color danger: "#EF4444"
    readonly property color dangerHover: "#F16060"
    readonly property color dangerPressed: "#CB3A3A"
    readonly property color dangerMuted: Qt.alpha(danger, 0.18)
    readonly property color dangerBorder: Qt.alpha(danger, 0.4)

    // Banners, preflight warnings, overrides.
    readonly property color warning: "#FBBF24"
    readonly property color warningMuted: Qt.alpha(warning, 0.18)
    readonly property color warningBorder: Qt.alpha(warning, 0.4)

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
