import QtQuick
import Visualis.Ui

// One line that says whether the audience sees what's being edited (#578). It only informs, so clicks go
// through it. Each view gives it a place that's always free, so nothing moves when it comes or goes.
Rectangle {
    id: bar

    property string text: ""
    // True while the audience, or the stage, sees it. The callout is then orange, as LIVE is, and otherwise grey.
    property bool lit: false

    visible: text !== ""
    enabled: false
    implicitWidth: Math.ceil(metrics.advanceWidth) + 14 + Theme.sm + 2 * (Theme.sm + 2) + 2   // the icon and margins
    implicitHeight: callout.implicitHeight
    radius: Theme.radiusSm
    color: Theme.bgPanel   // the callout is see-through, and a zoomed slide can be under it

    TextMetrics {
        id: metrics
        font: Theme.fontCaption
        text: bar.text
    }

    VCallout {
        id: callout
        anchors.fill: parent
        compact: true
        singleLine: true
        tone: bar.lit ? "live" : "neutral"
        icon: "monitor"
        font: Theme.fontCaption
        text: bar.text
    }
}
