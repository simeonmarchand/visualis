pragma Singleton

import QtQuick
import Visualis.Ui

// Decides whether a slide command would leave what's on air unchanged (#514, #530, #558). The menus
// bind their items to it. A key's command checks it again just before changing the song.
QtObject {
    // `command` is "delete", "cut", "paste", "duplicate" or "copy". It acts on slide `slideKey` of song
    // `songId`. Paste and Duplicate insert a slide after that one.
    function allows(command: string, songId: string, slideKey: string): bool {
        // Reading LiveState.slideKey makes a binding update when LiveState changes.
        if (LiveState.slideKey === "")
            return true
        switch (command) {
        case "delete":
        case "cut":
            return !LiveState.removingChangesAir(songId, slideKey)
        case "paste":
        case "duplicate":
            return !LiveState.insertingAfterChangesAir(songId, slideKey)
        }
        return true
    }

    // Whether disabling `slides` would leave what's on air unchanged. `slides` has a list of slide keys per
    // song id, as ShowSelection.keysBySong() gives them (#567).
    function allowsDisabling(slides: var): bool {
        return LiveState.slideKey === "" || !(slides[LiveState.songId] ?? []).includes(LiveState.slideKey)
    }
}
