pragma Singleton

import QtQuick
import Visualis.Ui

// The one rule for whether a slide command leaves what's on air alone (#514, #530, #558). The menus
// bind their items to it, and a key's command asks it again just before it changes the song.
QtObject {
    // `command` is "delete", "cut", "paste", "duplicate" or "copy", on slide `slideKey` of song `songId`.
    // Paste and Duplicate insert a slide after that one.
    function allows(command: string, songId: string, slideKey: string): bool {
        // Reading LiveState.slideKey makes a binding follow LiveState's changes.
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
}
