pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The text layer of a slide, drawn from its content (#93): every text region of the template
// in its frame and style, with the item's and the slide's overrides already applied. A
// region's text is plain unless the content marks it as styled, as scripture's markup does
// (#205). A presentation slide's image (#345) is drawn under the text. Two layers take turns,
// and each keeps its own slide's text, style and image. With a "fade"
// transition the new slide fades in on one while the old one fades out on the other; a "dip"
// fades the old one out and then the new one in; a "push" slides the new one in from the right
// as the old one leaves to the left (#414). With "cut" the swap is instant, with no animation
// frames. Clearing the text uses the live slide's transition (#96).
Item {
    id: root
    clip: push.running   // a pushed layer stays inside a preview of the live output

    // What to draw: the live slide's content by default; a preview passes its own.
    property slideContent content: LiveState.content
    // The output hides cleared text; a preview always shows its slide, and always cuts.
    property bool showsLive: true
    // Optional normalized frame override for zero-churn live resize previews in the editor.
    // Only the main region follows it: it's the one the editor drags.
    property rect frameOverride: Qt.rect(0, 0, 0, 0)

    property contentRegion blank
    // The main region's text showing now, or fading in; empty when the text is cleared or
    // there's no slide.
    readonly property string text: root.incomingText()
    property bool showingA: true
    // The other layer holds the next slide and shows it only after its image loads. A cut then
    // never shows an empty frame between two presentation slides.
    property bool revealPending: false

    readonly property bool cleared: root.showsLive && LiveState.textCleared

    // Functions, not bindings, so sync() always reads what `content` holds now.
    function mainRegion(): contentRegion {
        return root.content.regions.main ?? root.blank
    }
    function incomingText(): string {
        return root.cleared ? "" : root.mainRegion().text
    }
    function incomingImage(): url {
        return root.cleared ? "" : root.content.image
    }
    // {id, text, style, styled, order} for each region except main that has text, in drawing
    // order. Empty when the output is cleared.
    function otherRegions(): var {
        if (root.cleared)
            return []
        const regions = root.content.regions
        return Object.keys(regions).filter(id => id !== "main" && regions[id].text !== "").map(id => ({
            id: id, text: regions[id].text, style: regions[id].style, styled: regions[id].styled,
            order: regions[id].order
        })).sort((a, b) => a.order - b.order || a.id.localeCompare(b.id))
    }
    // Whether two regions lists draw the same, styles included, so a restyle that changes
    // nothing doesn't rebuild the regions' items.
    function sameRegions(a: var, b: var): bool {
        return a.length === b.length && a.every((r, i) => r.id === b[i].id && r.text === b[i].text
                                                && r.styled === b[i].styled && r.style == b[i].style
                                                && r.order === b[i].order)
    }
    // The key that tells one slide's text from another's, in every region. It uses the id, not the
    // drawing order, so moving a box changes only its stacking, with no transition.
    function textKey(main: string, others: var, image: url): string {
        const byId = others.slice().sort((a, b) => a.id.localeCompare(b.id))
        return JSON.stringify([main, byId.map(r => [r.id, r.text, r.styled]), image.toString()])
    }

    // Brings the layers up to date with `content`. Reads everything from `content` itself,
    // so it doesn't matter which change notified first.
    function sync() {
        const region = root.mainRegion()
        const text = root.incomingText()
        const others = root.otherRegions()
        const image = root.incomingImage()
        const key = root.textKey(text, others, image)
        const shown = root.showingA ? layerA : layerB
        if (key === shown.textKey) {
            root.revealPending = false   // back to the slide on screen before the next one loaded
            shown.textStyle = region.style   // a template edit: restyle in place
            shown.textOrder = region.order
            if (!root.sameRegions(shown.others, others))
                shown.others = others
            return
        }
        const incoming = root.showingA ? layerB : layerA
        fade.stop()
        dip.stop()
        // A slide cut short mid-push lands in place, so the next change starts from there.
        push.stop()
        shown.shift = 0
        incoming.shift = 0
        // A Next mid-fade lands on the slide still fading out: it goes at once, so its text
        // never changes while it shows.
        incoming.lyricOpacity = 0
        incoming.show(text, region, others, key, image)
        root.revealPending = true
        root.reveal()
    }

    // Swaps in the incoming layer after its image loads or fails to load. A layer with no image
    // swaps in at once.
    function reveal() {
        const incoming = root.showingA ? layerB : layerA
        if (!root.revealPending || !incoming.ready)
            return
        root.revealPending = false
        const shown = root.showingA ? layerA : layerB
        root.showingA = !root.showingA
        const transition = root.content.transition
        const animates = root.showsLive && transition.ms > 0
        if (animates && transition.kind === "fade") {
            fadeIn.target = incoming
            fadeOut.target = shown
            fade.duration = transition.ms
            fade.start()
        } else if (animates && transition.kind === "dip") {
            dipIn.target = incoming
            dipOut.target = shown
            dip.duration = transition.ms
            dip.start()
        } else if (animates && transition.kind === "push") {
            incoming.lyricOpacity = 1
            pushIn.target = incoming
            pushOut.target = shown
            push.duration = transition.ms
            push.start()
        } else {
            incoming.lyricOpacity = 1
            shown.lyricOpacity = 0
        }
    }

    onContentChanged: sync()
    onClearedChanged: sync()
    // Shown at once: a window opening (or reopening) shows what's live without a fade.
    Component.onCompleted: {
        const others = otherRegions()
        layerA.show(incomingText(), mainRegion(), others, textKey(incomingText(), others, incomingImage()),
                    incomingImage())
    }

    ParallelAnimation {
        id: fade
        objectName: "lyricsFade"
        property int duration
        NumberAnimation { id: fadeIn; property: "lyricOpacity"; to: 1; duration: fade.duration }
        NumberAnimation { id: fadeOut; property: "lyricOpacity"; to: 0; duration: fade.duration }
    }

    SequentialAnimation {
        id: dip
        property int duration
        NumberAnimation { id: dipOut; property: "lyricOpacity"; to: 0; duration: dip.duration / 2 }
        NumberAnimation { id: dipIn; property: "lyricOpacity"; to: 1; duration: dip.duration / 2 }
    }

    SequentialAnimation {
        id: push
        property int duration
        ParallelAnimation {
            NumberAnimation { id: pushIn; property: "shift"; from: 1; to: 0; duration: push.duration }
            NumberAnimation { id: pushOut; property: "shift"; from: 0; to: -1; duration: push.duration }
        }
        // Gone off the left edge: hidden, and back in place for its next slide.
        ScriptAction {
            script: {
                pushOut.target.lyricOpacity = 0
                pushOut.target.shift = 0
            }
        }
    }

    // Draws one region's text in the region's frame and style, over its box, with the text's shadow.
    component RegionText: Item {
        id: slot
        required property string textName
        objectName: textName + "Slot"   // the item that stacks, for the tests
        property string text
        property regionStyle textStyle
        property bool styled
        property real textOpacity
        property rect frameOverride: Qt.rect(0, 0, 0, 0)
        readonly property rect activeFrame: frameOverride.width > 0 && frameOverride.height > 0
            ? frameOverride : textStyle.frame
        readonly property int targetPixelSize: Math.max(1, Math.round(height * textStyle.maxSize))
        anchors.fill: parent

        RegionBox {
            id: box
            x: slot.width * slot.activeFrame.x
            y: slot.height * slot.activeFrame.y
            width: slot.width * slot.activeFrame.width
            height: slot.height * slot.activeFrame.height
            textStyle: slot.textStyle
            outputHeight: slot.height
            dim: slot.textOpacity
            hasContent: slot.text !== ""
            fillName: slot.textName + "Fill"
            strokeName: slot.textName + "Stroke"
            boxShadowName: slot.textName + "BoxShadow"

            Text {
                objectName: slot.textName
                anchors.fill: parent
                text: slot.text
                opacity: box.contentOpacity
                horizontalAlignment: slot.textStyle.horizontalAlignment
                verticalAlignment: slot.textStyle.verticalAlignment
                // Lyrics are never markup; scripture's comes styled from its expansion.
                textFormat: slot.styled ? Text.StyledText : Text.PlainText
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
    }

    // One slide's text: its main region, which the tests and the editor find by `lyricName`,
    // and each other region as `lyricName` + "_" + its id ("lyricsA_reference").
    component Layer: Item {
        id: textLayer
        required property string lyricName
        objectName: lyricName + "Layer"
        property string text
        property regionStyle textStyle
        property int textOrder   // main's place in the template; regions draw in that order
        property bool styled
        property var others: []
        property string textKey
        property url image
        property real lyricOpacity
        property real shift   // across the output, in output widths, while a push moves it
        property rect frameOverride: Qt.rect(0, 0, 0, 0)
        readonly property bool ready: slideImage.status !== Image.Loading
        x: shift * width
        width: parent.width
        height: parent.height
        visible: lyricOpacity > 0   // the idle layer's shadow pass costs nothing

        onReadyChanged: root.reveal()

        function show(main: string, region: contentRegion, regions: var, key: string, image: url) {
            textLayer.text = main
            textLayer.textStyle = region.style
            textLayer.textOrder = region.order
            textLayer.styled = region.styled
            textLayer.others = regions
            textLayer.textKey = key
            textLayer.image = image
        }

        // Decoded off the GUI thread at its drawn size, so a grid of tiles doesn't stall the GUI
        // or hold full-size images.
        Image {
            id: slideImage
            objectName: textLayer.lyricName + "Image"
            anchors.fill: parent
            source: textLayer.image
            fillMode: Image.PreserveAspectFit
            asynchronous: true
            sourceSize: Qt.size(textLayer.width, textLayer.height)
            opacity: textLayer.lyricOpacity
        }

        RegionText {
            z: textLayer.textOrder
            textName: textLayer.lyricName
            text: textLayer.text
            textStyle: textLayer.textStyle
            styled: textLayer.styled
            textOpacity: textLayer.lyricOpacity
            frameOverride: textLayer.frameOverride
        }

        Repeater {
            model: textLayer.others
            delegate: RegionText {
                required property var modelData
                z: modelData.order
                textName: textLayer.lyricName + "_" + modelData.id
                text: modelData.text
                textStyle: modelData.style
                styled: modelData.styled
                textOpacity: textLayer.lyricOpacity
            }
        }
    }

    Layer { id: layerA; lyricName: "lyricsA"; lyricOpacity: 1; frameOverride: root.frameOverride }
    Layer { id: layerB; lyricName: "lyricsB"; lyricOpacity: 0; frameOverride: root.frameOverride }
}
