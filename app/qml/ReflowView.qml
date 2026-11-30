import QtQuick

// Reflow mode (#154 stub): the song's lyrics as plain text, filled in later.
Item {
    objectName: "reflowView"

    property bool available: false
    readonly property bool dialogOpen: false
    function commitPending() {}
}
