import QtQuick
import Visualis.Ui

// Draws any stage template (#140, plan 5.5) from LiveState, owning no state of its own.
StageRegions {
    id: root

    // What each source shows now. The message line isn't in LiveState yet (plan 3.3), so it
    // shows nothing. Keep in step with stageDraws() in core/template/template.cpp, which falls
    // back to Default when a template draws nothing.
    texts: ({
        current_slide: LiveState.currentText,
        // Not nextText === "": a blank slide (an intro) is empty too.
        next_slide: !LiveState.hasSlide ? ""
                  : LiveState.nextSlideIndex >= 0 ? LiveState.nextText
                  : LiveState.nextIsEndOfService ? "(end of service)" : "(end of song)",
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
}
