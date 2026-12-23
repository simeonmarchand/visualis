import QtQuick
import Visualis.Ui

// The mark on the live slide, its item's header and its service in the sidebar (#577). While the audience
// sees the slide, it says LIVE and is filled orange. Otherwise it is hollow and shows LiveMark's word.
VBadge {
    tone: LiveMark.onScreen ? "live" : "neutral"
    filled: LiveMark.onScreen
    text: LiveMark.text
}
