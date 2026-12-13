pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Draws any stage template (#140, plan 5.5) from LiveState, owning no state of its own.
StageRegions {
    id: root

    // What each source shows now. The message line isn't in LiveState yet (plan 3.3), so it
    // shows nothing. Keep in step with stageDraws() in core/template/template.cpp, which falls
    // back to Default when a template draws nothing.
    // Not nextText === "": a blank slide (an intro) is empty too.
    readonly property bool hasNext: LiveState.hasSlide && LiveState.nextSlideIndex >= 0
    readonly property string endText: !LiveState.hasSlide || root.hasNext ? ""
                                    : LiveState.nextIsEndOfService ? "(end of service)" : "(end of song)"

    texts: ({
        current_slide: LiveState.currentText,
        next_slide: root.hasNext ? LiveState.nextText : root.endText,
        // A picture box shows this when it has no slide to draw.
        next_slide_image: root.endText,
        item_title: LiveState.hasSlide
                    ? root.titleLine(LiveState.songTitle, LiveState.slideIndex + 1, LiveState.slideCount)
                    : LiveState.songTitle,
        group_name: LiveState.groupLabel,
        notes: LiveState.currentNotes,
        next_slide_notes: LiveState.nextSlideNotes,
        next_slide_group: LiveState.nextSlideGroupLabel,
        next_arrangement_group: LiveState.nextArrangementGroupLabel
    })
    groupColors: ({
        group_name: LiveState.groupColor,
        next_slide_group: LiveState.nextSlideGroupColor,
        next_arrangement_group: LiveState.nextArrangementGroupColor
    })
    hasSlide: LiveState.hasSlide
    textCleared: LiveState.textCleared
    imageViews: ({
        current_slide_image: LiveState.hasSlide ? currentImage : null,
        next_slide_image: root.hasNext ? nextImage : null,
        audience_output: audienceImage
    })

    // The live slide with its text even while cleared (dimmed, like current_slide), never covered.
    Component {
        id: currentImage
        SlideImage {
            content: LiveState.content
            liveBackground: true
        }
    }

    // The slide Next goes to. Its background is the live one when Next keeps it, so a video keeps
    // playing there; another asset shows as its thumbnail.
    Component {
        id: nextImage
        SlideImage {
            content: LiveState.nextContent
            liveBackground: LiveState.nextBackgroundId !== "" && LiveState.nextBackgroundId === LiveState.backgroundId
                            && !LiveState.backgroundCleared
            backgroundStill: liveBackground || LiveState.nextBackgroundId === "" || MediaLibrary.revision < 0
                             ? "" : MediaLibrary.asset(LiveState.nextBackgroundId).thumbnail ?? ""
        }
    }

    // Exactly what the audience output shows (OutputWindow.qml).
    Component {
        id: audienceImage
        SlideImage {
            content: LiveState.content
            showsLive: true
            liveBackground: true
            coverable: true
            turnedOff: OutputController.turnedOff.includes("audience")
        }
    }
}
