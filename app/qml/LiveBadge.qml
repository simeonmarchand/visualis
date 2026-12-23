import QtQuick
import Visualis.Ui

// The mark on the live slide and its item's header (#577). It is LIVE, filled orange, while the
// audience sees the slide, else hollow with the word LiveMark gives.
VBadge {
    readonly property bool onScreen: LiveMark.state === LiveMark.Live

    tone: onScreen ? "live" : "neutral"
    filled: onScreen
    text: LiveMark.text
}
