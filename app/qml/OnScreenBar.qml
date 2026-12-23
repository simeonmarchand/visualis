import QtQuick
import Visualis.Ui

// One line that says whether the audience sees what is being edited (#578). It has no controls, so clicks
// pass through it. Each view reserves space for it, so nothing moves when it shows or hides.
Rectangle {
    id: bar

    // Whether the open document is live. Theme mode sets `text` and `lit` instead.
    property bool live: false
    property string text: live ? LiveMark.sentence : ""
    // True while the audience or the stage sees it. The callout is then orange, like LIVE. Otherwise it is grey.
    property bool lit: LiveMark.onScreen
    // More detail, shown in a tooltip.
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
