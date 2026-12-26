pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Draws any stage template (#140, plan 5.5) from LiveState, owning no state of its own.
StageRegions {
    id: root

    // What each source shows now.
    // Not nextText === "", because a blank slide, such as an intro, is empty too.
    readonly property bool hasNext: LiveState.hasSlide && LiveState.nextSlideIndex >= 0
    readonly property string endText: !LiveState.hasSlide || root.hasNext ? ""
                                    : LiveState.nextIsEndOfService ? "(end of service)" : "(end of song)"

    // This is a separate property so that `texts` is rebuilt when the reading changes, not on every
    // tick of `now`.
    readonly property string itemTime: LiveState.itemTiming.text(root.now)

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
        next_arrangement_group: LiveState.nextArrangementGroupLabel,
        message: LiveState.stageMessage.text,
        video_time_left: BackgroundPlayer.timeLeft,
        item_time: root.itemTime
    })
    groupColors: ({
        group_name: LiveState.groupColor,
        next_slide_group: LiveState.nextSlideGroupColor,
        next_arrangement_group: LiveState.nextArrangementGroupColor
    })
    timerText: LiveState.stageTimer.live.text(root.now)
    timerCounting: LiveState.stageTimer.counting
    hasSlide: LiveState.hasSlide
    textCleared: LiveState.textCleared
    slideAspect: OutputController.audienceAspect
    // Only while the window shows, so a stage output with no display takes no video frames.
    readonly property bool drawsPictures: Window.window?.visible ?? false
    imageViews: !root.drawsPictures ? ({}) : ({
        current_slide_image: LiveState.hasSlide ? currentImage : null,
        next_slide_image: root.hasNext ? nextImage : null,
        audience_output: audienceImage
    })

    // Works like SlideImage.outputCovered, for an audience mirror.
    property bool outputCovered: false

    // Works like SlideImage.textChanging(). The stage's own text always cuts, so only an audience mirror
    // moves.
    function textChanging(): bool {
        return root.pictures().some(p => (p as SlideImage)?.textChanging() ?? false)
    }

    // With an old `now`, a timer that just started would show too much time left.
    Connections {
        target: LiveState.stageTimer
        function onChanged() { root.now = new Date() }
    }

    // The live slide, with its text even while cleared, dimmed like current_slide. It is never covered.
    Component {
        id: currentImage
        SlideImage {
            liveBackground: true
            outputAspect: root.slideAspect
        }
    }

    // The slide Next goes to. When Next keeps the live background, this slide draws it, so a video
    // keeps playing there. Another asset shows as its thumbnail, and a color (#399) as a solid fill.
    Component {
        id: nextImage
        SlideImage {
            content: LiveState.nextContent
            outputAspect: root.slideAspect
            liveBackground: LiveState.nextBackgroundId !== "" && LiveState.nextBackgroundId === LiveState.backgroundId
                            && !LiveState.backgroundCleared
            backgroundColor: LiveState.nextBackgroundColor
            backgroundAsset: MediaLibrary.revision >= 0 && LiveState.nextBackgroundId !== "" && backgroundColor === ""
                             ? MediaLibrary.asset(LiveState.nextBackgroundId) : {}
        }
    }

    Component {
        id: audienceImage
        SlideImage {
            mirrorsAudience: true
            liveBackground: true
            outputAspect: root.slideAspect
            outputCovered: root.outputCovered
            onScreen: root.visible   // the mirror's own box can hide it to draw its shadow
        }
    }
}
