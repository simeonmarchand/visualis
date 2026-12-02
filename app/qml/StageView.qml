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
                  : LiveState.slideIndex + 1 < LiveState.slideCount ? LiveState.nextText : "(end of song)",
        item_title: LiveState.hasSlide
                    ? root.titleLine(LiveState.songTitle, LiveState.slideIndex + 1, LiveState.slideCount)
                    : LiveState.songTitle,
        group_name: LiveState.groupLabel,
        notes: LiveState.currentNotes
    })
    groupColor: LiveState.groupColor
    hasSlide: LiveState.hasSlide
    textCleared: LiveState.textCleared
}
