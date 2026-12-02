import QtQuick
import QtQuick.Effects
import Visualis.Ui

// The text layer of a slide, drawn from its content (#93): the main region's text in the
// template's frame and style, with the item's and the slide's overrides already applied.
// Two Text items take turns, each keeping its own slide's text and style. With a "fade"
// transition the new slide fades in on one while the old one fades out on the other; with
// "cut" the swap is instant, with no animation frames. Clearing the text uses the live
// slide's transition (#96).
Item {
    id: root

    // What to draw: the live slide's content by default; a preview passes its own.
    property slideContent content: LiveState.content
    // The output hides cleared text; a preview always shows its slide, and always cuts.
    property bool showsLive: true
    // Optional normalized frame override for zero-churn live resize previews in the editor.
    property rect frameOverride: Qt.rect(0, 0, 0, 0)

    property contentRegion blank
    // What's showing now, or fading in; empty when the text is cleared or there's no slide.
    readonly property string text: root.incomingText()
    property bool showingA: true

    readonly property bool cleared: root.showsLive && LiveState.textCleared

    // Functions, not bindings, so sync() always reads what `content` holds now.
    function mainRegion() {
        return root.content.regions.main ?? root.blank
    }
    function incomingText() {
        return root.cleared ? "" : root.mainRegion().text
    }

    // Brings the Text items up to date with `content`. Reads everything from `content` itself,
    // so it doesn't matter which change notified first.
    function sync() {
        const region = root.mainRegion()
        const text = root.incomingText()
        const shown = root.showingA ? layerA : layerB
        if (text === shown.text) {
            shown.textStyle = region.style   // a template edit: restyle in place
            return
        }
        const incoming = root.showingA ? layerB : layerA
        fade.stop()
        // A Next mid-fade lands on the slide still fading out: it goes at once, so its text
        // never changes while it shows.
        incoming.lyricOpacity = 0
        incoming.text = text
        incoming.textStyle = region.style
        root.showingA = !root.showingA
        const transition = root.content.transition
        if (root.showsLive && transition.kind === "fade" && transition.ms > 0) {
            fadeIn.target = incoming
            fadeOut.target = shown
            fade.duration = transition.ms
            fade.start()
        } else {
            incoming.lyricOpacity = 1
            shown.lyricOpacity = 0
        }
    }

    onContentChanged: sync()
    onClearedChanged: sync()
    // Shown at once: a window opening (or reopening) shows what's live without a fade.
    Component.onCompleted: {
        layerA.text = incomingText()
        layerA.textStyle = mainRegion().style
    }

    ParallelAnimation {
        id: fade
        objectName: "lyricsFade"
        property int duration
        NumberAnimation { id: fadeIn; property: "lyricOpacity"; to: 1; duration: fade.duration }
        NumberAnimation { id: fadeOut; property: "lyricOpacity"; to: 0; duration: fade.duration }
    }

    // One slide's text in its frame and style, with optional box fill and shadow.
    component Layer: Item {
        id: slot
        required property string lyricName
        property string text
        property regionStyle textStyle
        property real lyricOpacity
        property rect frameOverride: Qt.rect(0, 0, 0, 0)
        readonly property rect activeFrame: frameOverride.width > 0 && frameOverride.height > 0
            ? frameOverride : textStyle.frame
        readonly property int targetPixelSize: Math.max(1, Math.round(height * textStyle.maxSize))
        readonly property real padPx: textStyle.fill.enabled
            ? Math.min(Math.round(height * textStyle.fill.padding),
                       Math.floor(Math.max(0, Math.min(width * activeFrame.width, height * activeFrame.height) - 2) / 2))
            : 0
        anchors.fill: parent
        visible: lyricOpacity > 0   // the idle layer's shadow pass costs nothing

        Rectangle {
            objectName: slot.lyricName + "Fill"
            x: slot.width * slot.activeFrame.x
            y: slot.height * slot.activeFrame.y
            width: slot.width * slot.activeFrame.width
            height: slot.height * slot.activeFrame.height
            visible: slot.textStyle.fill.enabled && slot.text !== ""
            color: slot.textStyle.fill.color
            opacity: slot.lyricOpacity * slot.textStyle.opacity * slot.textStyle.fill.opacity
            radius: Math.round(slot.height * slot.textStyle.fill.radius)
        }

        Item {
            id: frame
            x: slot.width * slot.activeFrame.x
            y: slot.height * slot.activeFrame.y
            width: slot.width * slot.activeFrame.width
            height: slot.height * slot.activeFrame.height
            visible: !slot.textStyle.shadow.enabled   // drawn through the shadow effect instead

            Text {
                objectName: slot.lyricName
                anchors.fill: parent
                anchors.margins: slot.padPx
                text: slot.text
                opacity: slot.lyricOpacity * slot.textStyle.opacity
                horizontalAlignment: slot.textStyle.horizontalAlignment
                verticalAlignment: slot.textStyle.verticalAlignment
                textFormat: Text.PlainText   // lyrics are never markup
                wrapMode: Text.WordWrap
                // Shrink to fit the frame; at the smallest size, elide rather than overflow.
                fontSizeMode: Text.Fit
                font.pixelSize: slot.targetPixelSize
                minimumPixelSize: Math.max(1, Math.round(slot.height * slot.textStyle.minSize))
                elide: Text.ElideRight
                font.family: slot.textStyle.fontFamily
                font.weight: slot.textStyle.weight
                font.italic: slot.textStyle.italic
                font.underline: slot.textStyle.underline
                font.strikeout: slot.textStyle.strikeout
                font.capitalization: slot.textStyle.capitalization
                font.letterSpacing: slot.targetPixelSize * slot.textStyle.letterSpacing
                lineHeight: slot.textStyle.lineHeight
                color: slot.textStyle.color
                // QML draws a 1 px outline; wider ones are left for later.
                style: slot.textStyle.outline.width > 0 ? Text.Outline : Text.Normal
                styleColor: slot.textStyle.outline.color
            }
        }

        MultiEffect {
            visible: slot.textStyle.shadow.enabled
            source: frame
            anchors.fill: frame
            shadowEnabled: true
            shadowColor: slot.textStyle.shadow.color
            shadowOpacity: slot.textStyle.shadow.opacity
            shadowBlur: slot.textStyle.shadow.blur
            shadowHorizontalOffset: slot.height * slot.textStyle.shadow.offset
            shadowVerticalOffset: slot.height * slot.textStyle.shadow.offset
            autoPaddingEnabled: true
        }
    }

    Layer { id: layerA; lyricName: "lyricsA"; lyricOpacity: 1; frameOverride: root.frameOverride }
    Layer { id: layerB; lyricName: "lyricsB"; lyricOpacity: 0; frameOverride: root.frameOverride }
}
