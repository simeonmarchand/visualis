import QtQuick
import Visualis.Ui

// Sets how long one still, or every still in a playlist, stays up before the next file (#574).
LengthDialog {
    id: dialog
    objectName: "stillLengthDialog"
    title: "Stays Up"
    namePrefix: "stillLength"
    zeroProblem: "Enter a length, or choose Until Replaced."
    note: "Then the next file in the playlist shows."
    resetText: "Until Replaced"

    property list<string> stills: []   // asset ids

    // `files` are the stills in the format of MediaLibrary.assets. The field starts at the length they
    // share, or at 10 seconds.
    function openFor(files: var, what: string) {
        stills = files.map(f => f.id)
        subject = what
        const shared = files.every(f => f.stillMs === files[0].stillMs) ? files[0].stillMs : 0
        openWith(shared > 0 ? Math.round(shared / 1000) : 10)
    }

    // 0 means they stay up until something replaces them.
    onStoreRequested: length => dialog.stored(MediaLibrary.setStillMs(stills, length * 1000), MediaLibrary.report)
}
