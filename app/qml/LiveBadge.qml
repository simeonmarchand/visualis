import QtQuick
import Visualis.Ui

// The mark on the live slide, its item's header and its service in the sidebar (#577). It is LIVE, filled orange, while the
// audience sees the slide, else hollow with the word LiveMark gives.
VBadge {
    tone: LiveMark.onScreen ? "live" : "neutral"
    filled: LiveMark.onScreen
    text: LiveMark.text
}
