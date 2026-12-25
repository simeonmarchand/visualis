pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// A slide as the audience output draws it. It has a background and the text layer. For the
// audience, it also has the lower third, the props, the cover and the black of a turned-off output. OutputPicture uses this
// component for the audience output, and the stage's picture boxes draw it too (#392), so a
// mirror of the audience is the same component. It is a view only and shows what it's given.
//
// The stage draws its own copy instead of reading the audience window's pixels. The windows have
// separate scene graphs, and reading the pixels would be a GPU-to-CPU read every frame. Video is
// still decoded once, because BackgroundPlayer sends each frame to every view.
Item {
    id: root

    property slideContent content: LiveState.content
    // True draws exactly what the audience sees: cleared text hidden, the slide's transitions, go
    // to black or logo (#360), and black while the audience output is off (#422). False always
    // shows the slide's text and cuts between slides, as a preview does.
    property bool mirrorsAudience: false
    // True draws the background as the player plays it. False draws `backgroundAsset`, if set, or
    // `backgroundColor` ("#RRGGBB", #399), if set.
    property bool liveBackground: false
    // An image or video with the thumbnail, scaling and kind of MediaLibrary.asset(), or {} for none.
    // It's drawn with its scaling, as the output draws the file (#420).
    property var backgroundAsset: ({})
    property string backgroundColor
    // False leaves out the black under the picture, for a view that draws its own (a tile's
    // rounded preview).
    property bool backdrop: true
    // AudienceLyrics.frameOverride, for an editor's preview while it drags the main region.
    property rect frameOverride: Qt.rect(0, 0, 0, 0)
    // AudienceLyrics.outputAspect, for a preview whose shape isn't exactly the output's.
    property real outputAspect: width / height
    // True while the output that draws this covers it, as a test pattern does. AudienceLyrics.covered explains why.
    property bool outputCovered: false
    // Works like AudienceLyrics.onScreen.
    property bool onScreen: visible
    readonly property bool audienceOff: mirrorsAudience && OutputController.turnedOff.includes("audience")
    readonly property bool covered: outputCovered || liveCover.up || audienceOff
    // The text layer's words, or "" when the layer shows no text.
    readonly property string text: lyrics.text
    // For an export's picture (#606). These say whether the slide's image or its background is still loading,
    // and whether the slide's image failed to load.
    readonly property bool loading: lyrics.imageStatus === Image.Loading || still.status === Image.Loading
    readonly property bool imageFailed: lyrics.imageStatus === Image.Error

    // Returns whether a text layer is drawing a fade, dip or push, or is scrolling text, for the performance statistics
    // (#425). It's a function, so nothing evaluates it while they're off.
    function textChanging(): bool {
        return lyrics.changing || ((lowerThird.item as AudienceLyrics)?.changing ?? false)
    }

    clip: true

    Rectangle {
        anchors.fill: parent
        visible: root.backdrop
        color: "black"   // the audience window's color
    }

    // The background doesn't depend on the text, so slide changes never touch it.
    Loader {
        anchors.fill: parent
        active: root.liveBackground
        sourceComponent: BackgroundView { objectName: "background" }
    }

    Rectangle {
        objectName: "slideColor"
        anchors.fill: parent
        visible: !root.liveBackground && root.backgroundColor !== ""
        color: root.backgroundColor || "black"
    }

    Image {
        id: still
        objectName: "slideStill"
        anchors.fill: parent
        visible: !root.liveBackground
        source: root.liveBackground ? "" : root.backgroundAsset.thumbnail ?? ""
        // Reading fillMode makes this re-evaluate when the setting changes.
        fillMode: BackgroundPlayer.fillMode !== ""
                  && BackgroundPlayer.fitsAsset(root.backgroundAsset.scaling ?? "", root.backgroundAsset.kind ?? "")
                  ? Image.PreserveAspectFit : Image.PreserveAspectCrop
        asynchronous: true
    }

    AudienceLyrics {
        id: lyrics
        objectName: "audienceLyrics"
        anchors.fill: parent
        content: root.content
        showsLive: root.mirrorsAudience
        frameOverride: root.frameOverride
        outputAspect: root.outputAspect
        covered: root.covered
        onScreen: root.onScreen
    }

    // Lower-third layer (#385), above the content layer and below the cover.
    Loader {
        id: lowerThird
        anchors.fill: parent
        active: root.mirrorsAudience
        sourceComponent: AudienceLyrics {
            objectName: "audienceLowerThird"
            layerPrefix: "lowerThird"
            liveLayer: "lowerThird"
            outputRole: "main"
            outputAspect: root.outputAspect
            covered: root.covered
            onScreen: root.onScreen
            showsLive: true
            showsImage: false
        }
    }

    PropsLayer {
        anchors.fill: parent
        shown: root.mirrorsAudience
        outputAspect: root.outputAspect
    }

    // The cover is live state, so the next slide uncovers it.
    LiveCover {
        id: liveCover
        objectName: "liveCover"
        anchors.fill: parent
        shown: root.mirrorsAudience
    }

    Rectangle {
        objectName: "audienceOff"
        anchors.fill: parent
        color: "black"
        visible: root.audienceOff
    }
}
