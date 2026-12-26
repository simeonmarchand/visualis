pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The text layer of a slide, drawn from its content (#93): every text region of the template
// in its frame and style, with the item's and the slide's overrides already applied. A
// region's text is plain unless the content marks it as styled, as scripture's markup does
// (#205). A presentation slide's image (#345) is drawn under the text. Two layers take turns,
// and each keeps its own slide's text, style and image. With a "fade"
// transition the new slide fades in on one while the old one fades out on the other. A "dip"
// fades the old one out and then the new one in. A "push" slides the new one in from the right
// as the old one leaves to the left (#414). A "cut" swaps them at once, with no animation
// frames. Clearing the text uses the live slide's transition (#96).
Item {
    id: root
    clip: true   // a pushed layer stays inside a preview of the live output

    // What to draw: the live slide's content by default; a preview passes its own.
    property slideContent content: LiveState.content
    // The output hides cleared text; a preview always shows its slide, and always cuts.
    property bool showsLive: true
    // False leaves out a presentation slide's image, as the livestream does (#386), because a
    // full-frame picture would cover the key color.
    property bool showsImage: true
    // Optional normalized frame override for zero-churn live resize previews in the editor.
    // Only the main region follows it: it's the one the editor drags.
    property rect frameOverride: Qt.rect(0, 0, 0, 0)
    // The width / height of the output that this view stands for. Text that grows to fill its box takes the
    // size it has on that output (#402), even in a preview whose own shape is rounded or fixed at 16:9.
    property real outputAspect: width / height
    // Prefix for the A/B layers' objectNames, so lower-third layers don't collide with lyrics.
    property string layerPrefix: "lyrics"
    // Which LiveState layer to track when `showsLive` is true: "content" or "lowerThird" (#385).
    // Read atomically with its cleared flag on LiveState.changed so binding order never flashes
    // a previously cleared slide when a routed-away slide goes live (#387).
    property string liveLayer: "content"
    // True while something opaque, such as black or a test pattern, covers this view. Scrolling text then requests no
    // frames (#599). The text's position comes from the clock, so it is correct in the first frame after the cover goes.
    property bool covered: false
    // Whether this view is drawn. If an effect draws the view, as a stage box's shadow does, the effect hides the view
    // itself. The view's owner then sets this from outside the effect.
    property bool onScreen: visible
    // Optional route filter for the lower-third layer (#387): "main", "livestream", or "" for all.
    property string outputRole: ""

    property contentRegion blank
    readonly property var noPasses: ({})
    property scrollPass noPass
    // The main region's text showing now, or fading in; empty when the text is cleared or
    // there's no slide.
    readonly property string text: root.incomingText()
    property bool showingA: true
    // The other layer holds the next slide and shows it only after its image loads. A cut then
    // never shows an empty frame between two presentation slides.
    property bool revealPending: false
    // The status of the slide's image. It's Loading until the slide shows, so an export knows when to save
    // its picture (#606).
    readonly property int imageStatus: revealPending ? Image.Loading : (showingA ? layerA : layerB).imageStatus
    // Guards sync() against property-initialization signals firing before Component.onCompleted
    // (for example `liveLayer` changing before `outputRole` is set when an output opens).
    property bool completed: false

    property bool cleared: root.showsLive && LiveState.textCleared

    // The change to the slide showing now (#414): its transition, how far through it is, and the
    // opacity the slide going out had when it began.
    property layerTransition changeTransition
    property real progress: 1
    // True while a fade, dip or push draws, or while text scrolls.
    readonly property bool changing: change.running || scrollClock.active
    property real outFrom: 0

    // Functions, not bindings, so sync() always reads what `content` and LiveState hold now.
    function activeContent(): slideContent {
        if (!root.showsLive)
            return root.content
        return root.liveLayer === "lowerThird" ? LiveState.lowerThird : LiveState.content
    }
    function isCleared(): bool {
        const layerCleared = root.showsLive
            ? (root.liveLayer === "lowerThird" ? LiveState.lowerThirdCleared : LiveState.textCleared)
            : root.cleared
        if (layerCleared)
            return true
        const current = root.activeContent()
        if (root.outputRole === "main")
            return !current.showsOnMain
        if (root.outputRole === "livestream")
            return !current.showsOnLivestream
        return false
    }
    function mainRegion(): contentRegion {
        return root.activeContent().regions.main ?? root.blank
    }
    function incomingText(): string {
        return root.isCleared() ? "" : root.mainRegion().text
    }
    function incomingImage(): url {
        return root.isCleared() || !root.showsImage ? "" : root.activeContent().image
    }
    // {id, text, style, styled, order} for each region except main that has text, in drawing
    // order. Empty when the output is cleared.
    function otherRegions(): var {
        if (root.isCleared())
            return []
        const regions = root.activeContent().regions
        return Object.keys(regions).filter(id => id !== "main" && regions[id].text !== "").map(id => ({
            id: id, text: regions[id].text, style: regions[id].style, styled: regions[id].styled,
            order: regions[id].order
        })).sort((a, b) => a.order - b.order || a.id.localeCompare(b.id))
    }
    // The passes of the live scrolling text by region id, from TextScroll (#599). Each layer keeps its own passes, so the
    // text of an outgoing slide keeps moving from its current position. If a slide has no scrolling text, this doesn't
    // call TextScroll.
    function scrollPasses(): var {
        return root.showsLive && !root.isCleared() && root.activeContent().scrolls
            ? TextScroll.passes(root.liveLayer) : root.noPasses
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
        if (!root.completed)
            return
        const region = root.mainRegion()
        const text = root.incomingText()
        const others = root.otherRegions()
        const image = root.incomingImage()
        const key = root.textKey(text, others, image)
        const shown = root.showingA ? layerA : layerB
        if (key === shown.textKey) {
            root.revealPending = false   // back to the slide on screen before the next one loaded
            shown.aspect = root.activeContent().aspect   // a template edit: restyle in place
            shown.textStyle = region.style
            shown.textOrder = region.order
            shown.passes = root.scrollPasses()
            if (!root.sameRegions(shown.others, others))
                shown.others = others
            return
        }
        const incoming = root.showingA ? layerB : layerA
        change.stop()
        // A Next during a change finds the old slide still going out. It leaves at once, so its text
        // never changes while it shows.
        incoming.lyricOpacity = 0
        incoming.show(text, region, others, key, image, root.scrollPasses(), root.activeContent().aspect)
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
        const transition = root.activeContent().transition
        root.changeTransition = transition
        // The slide going out starts from its current state, which can be partway through the last change.
        root.outFrom = shown.lyricOpacity
        if (root.showsLive && transition.kind !== "cut" && transition.ms > 0) {
            root.drawChange(0)
            change.duration = transition.ms
            change.start()
        } else {
            root.drawChange(1)
        }
    }

    // Draws both layers `progress` (0 to 1) through the change to the one showing, as transitionMix
    // returns, so each kind looks the same as on the background (#414). A slide cut short mid-push
    // moves back into place at once when the next change starts.
    function drawChange(progress: real) {
        const mix = root.changeTransition.mix(progress, false)
        const incoming = root.showingA ? layerA : layerB
        const outgoing = root.showingA ? layerB : layerA
        incoming.lyricOpacity = mix.inOpacity
        incoming.shift = mix.inOffset
        outgoing.lyricOpacity = root.outFrom * mix.outOpacity
        outgoing.shift = mix.outOffset
    }

    Connections {
        target: LiveState
        enabled: root.showsLive
        function onChanged() {
            root.sync()
        }
    }
    // The audience output's shape changed, so the length of each pass changed. This also listens while the view is
    // covered, but not when the only text that scrolls is an earlier slide's.
    Connections {
        target: (root.showingA || root.revealPending) && layerA.scrolls
                || (!root.showingA || root.revealPending) && layerB.scrolls ? TextScroll : null
        function onOutputChanged() {
            root.sync()
        }
    }
    onContentChanged: if (!root.showsLive) sync()
    onClearedChanged: if (!root.showsLive) sync()
    onShowsLiveChanged: sync()
    onLiveLayerChanged: sync()
    onOutputRoleChanged: sync()
    // Shown at once: a window opening (or reopening) shows what's live without a fade.
    Component.onCompleted: {
        const others = otherRegions()
        layerA.show(incomingText(), mainRegion(), others, textKey(incomingText(), others, incomingImage()),
                    incomingImage(), scrollPasses(), activeContent().aspect)
        root.completed = true
    }

    NumberAnimation {
        id: change
        objectName: root.layerPrefix + "Change"
        target: root
        property: "progress"
        from: 0
        to: 1
    }
    onProgressChanged: drawChange(progress)

    // Both layers use one clock, so text that stays from one slide to the next doesn't jump.
    Loader {
        id: scrollClock
        active: layerA.moving || layerB.moving
        sourceComponent: ScrollClock {}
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
        property scrollPass pass
        property real scrollTime
        // The width / height of what this item stands for: the template's shape, else the output's.
        property real fullAspect
        property rect frameOverride: Qt.rect(0, 0, 0, 0)
        readonly property rect activeFrame: frameOverride.width > 0 && frameOverride.height > 0
            ? frameOverride : textStyle.frame
        readonly property int targetPixelSize: Math.max(1, Math.round(height * textStyle.maxSize))
        // Text.Fit shrinks the words but not the text in <font size> tags. Text with those tags starts at
        // the size that fits, so Qt sizes the tags from it (#592). Text that grows starts at the size that
        // fills the box (#402). A list starts at the size that fits beside that size's indent (#600).
        readonly property int startPixelSize: styled || textStyle.growToFit || isList
            ? RegionFit.pixelSize(wrappedText, textStyle, styled, activeFrame, Qt.size(width, height), fullAspect)
            : targetPixelSize
        readonly property bool isList: textStyle.isList && text !== ""
        // ScrollingText draws text that scrolls (#599), and `words` draws the rest.
        readonly property bool scrolls: textStyle.scroll.enabled && RegionFit.scrolls(text, textStyle, styled)
        readonly property string wrappedText: scrolls ? "" : text
        // The indent comes from the starting size. If it came from the size that Text.Fit chose, the indent
        // and that size would depend on each other.
        readonly property int listIndent: isList
            ? RegionFit.drawnIndent(text, textStyle, styled, activeFrame, Qt.size(width, height), startPixelSize) : 0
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
            // The bars use the size that Text.Fit chose.
            bars: slot.textStyle.fill.enabled && slot.textStyle.fill.lines && !slot.scrolls
                ? RegionFit.lineBars(slot.text, slot.textStyle, slot.styled, slot.activeFrame,
                                     Qt.size(slot.width, slot.height), slot.startPixelSize,
                                     words.fontInfo.pixelSize) : null
            fillName: slot.textName + "Fill"
            strokeName: slot.textName + "Stroke"
            boxShadowName: slot.textName + "BoxShadow"

            Text {
                id: words
                objectName: slot.scrolls ? "" : slot.textName
                anchors.fill: parent
                anchors.leftMargin: slot.listIndent
                text: slot.wrappedText
                opacity: box.contentOpacity
                horizontalAlignment: slot.textStyle.horizontalAlignment
                verticalAlignment: slot.textStyle.verticalAlignment
                // Lyrics are never markup; scripture's comes styled from its expansion.
                textFormat: slot.styled ? Text.StyledText : Text.PlainText
                wrapMode: Text.WordWrap
                // Shrink to fit the frame; at the smallest size, elide rather than overflow.
                fontSizeMode: Text.Fit
                font.pixelSize: slot.startPixelSize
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

            Loader {
                active: slot.isList
                sourceComponent: ListMarkers {
                    objectName: slot.textName + "Markers"
                    opacity: words.opacity
                    textStyle: slot.textStyle
                    pixelSize: words.fontInfo.pixelSize
                    markers: RegionFit.drawnMarkers(slot.text, slot.textStyle, slot.styled, slot.activeFrame,
                                                    Qt.size(slot.width, slot.height), slot.startPixelSize,
                                                    words.fontInfo.pixelSize)
                }
            }

            Loader {
                anchors.fill: parent
                active: slot.scrolls
                sourceComponent: ScrollingText {
                    textName: slot.textName
                    opacity: box.contentOpacity
                    line: RegionFit.scrollLine(slot.text, slot.textStyle, slot.activeFrame, Qt.size(slot.width, slot.height))
                    textStyle: slot.textStyle
                    letterSpacing: slot.targetPixelSize * slot.textStyle.letterSpacing
                    pass: slot.pass
                    moves: root.showsLive
                    time: slot.scrollTime
                }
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
        property real aspect   // of its slide's template (#603), or 0 to fill the output
        property int textOrder   // main's place in the template; regions draw in that order
        property bool styled
        property var others: []
        property string textKey
        property url image
        property var passes: root.noPasses
        readonly property bool scrolls: Object.keys(passes).length > 0
        // Whether that text scrolls where someone can see it. The window's items stay visible while the window is hidden.
        readonly property bool moving: scrolls && lyricOpacity > 0 && root.onScreen && !root.covered
                                       && (root.Window.window?.visible ?? false)
        readonly property real scrollTime: moving ? (scrollClock.item as ScrollClock)?.time ?? 0 : 0
        property real lyricOpacity
        property real shift   // across the output, in output widths, while a push moves it
        property rect frameOverride: Qt.rect(0, 0, 0, 0)
        readonly property int imageStatus: slideImage.status
        readonly property bool ready: slideImage.status !== Image.Loading
        x: shift * width
        width: parent.width
        height: parent.height
        visible: lyricOpacity > 0   // the idle layer's shadow pass costs nothing

        onReadyChanged: root.reveal()

        function show(main: string, region: contentRegion, regions: var, key: string, image: url, passes: var, aspect: real) {
            textLayer.text = ""   // so the search for the text's size runs once, not at each property
            textLayer.aspect = aspect
            textLayer.passes = passes
            textLayer.textStyle = region.style
            textLayer.textOrder = region.order
            textLayer.styled = region.styled
            textLayer.text = main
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

        // The boxes' place: the whole layer, or the middle of it at the template's shape (#603), as large as fits.
        // Its share comes from the output's shape and not the view's, so a preview of another shape stretches it
        // as it does the rest of the picture. It doesn't clip, so a shadow or a turned box can reach past it.
        Item {
            id: area
            objectName: textLayer.lyricName + "Area"
            readonly property bool shaped: textLayer.aspect > 0
            readonly property real aspect: shaped ? textLayer.aspect : root.outputAspect

            // `whole`, or the part of it that a `ratio` below 1 gives, in whole pixels so that the text stays sharp.
            function part(whole: real, ratio: real): real {
                return area.shaped && ratio < 1 ? Math.round(whole * ratio) : whole
            }
            width: part(parent.width, aspect / root.outputAspect)
            height: part(parent.height, root.outputAspect / aspect)
            x: Math.round((parent.width - width) / 2)
            y: Math.round((parent.height - height) / 2)

            RegionText {
                z: textLayer.textOrder
                textName: textLayer.lyricName
                text: textLayer.text
                textStyle: textLayer.textStyle
                styled: textLayer.styled
                textOpacity: textLayer.lyricOpacity
                fullAspect: area.aspect
                pass: textLayer.passes.main ?? root.noPass
                scrollTime: textLayer.scrollTime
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
                    fullAspect: area.aspect
                    pass: textLayer.passes[modelData.id] ?? root.noPass
                    scrollTime: textLayer.scrollTime
                }
            }
        }
    }

    Layer { id: layerA; lyricName: root.layerPrefix + "A"; lyricOpacity: 1; frameOverride: root.frameOverride }
    Layer { id: layerB; lyricName: root.layerPrefix + "B"; lyricOpacity: 0; frameOverride: root.frameOverride }
}
