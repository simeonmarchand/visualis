import QtQuick
import Visualis.Ui

// One line that says whether the audience sees what's being edited (#578). It only informs, so clicks go
// through it. Each view gives it a place that's always free, so nothing moves when it comes or goes.
Rectangle {
    id: bar

    // Whether the open document is live. Theme mode sets `text` and `lit` instead.
    property bool live: false
    property string text: live ? LiveMark.sentence : ""
    // True while the audience, or the stage, sees it. The callout is then orange, as LIVE is, and otherwise grey.
    property bool lit: LiveMark.onScreen
    // More to say, in a tooltip.
    property string detail: ""

    visible: text !== ""
    implicitWidth: callout.oneLineWidth
    implicitHeight: callout.implicitHeight
    radius: Theme.radiusSm
    color: Theme.bgPanel   // the callout is see-through, and a zoomed slide can be under it

    VCallout {
        id: callout
        anchors.fill: parent
        enabled: false   // a ScrollView takes clicks
        compact: true
        singleLine: true
        tone: bar.lit ? "live" : "neutral"
        icon: "monitor"
        font: Theme.fontCaption
        text: bar.text
    }

    HoverHandler { id: hover }
    VTooltip {
        objectName: "onScreenDetail"
        visible: hover.hovered && bar.detail !== ""
        text: bar.detail
    }
}
