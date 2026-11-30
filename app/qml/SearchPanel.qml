pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// One search over songs, media, services and items (#160): a popover off the toolbar's
// search field. Not a modal, so it never counts toward Main's dialogOpen: the field keeps the
// focus, and the operator keys are off only while it's typed in. Open (a click or Return)
// never takes anything live; only Show does.
Popup {
    id: panel
    objectName: "searchPanel"

    required property TextField field

    signal leaveRequested()   // out of the field, so the keys drive the output again

    parent: field
    x: field.width - width
    y: field.height + Theme.xs
    width: 440
    padding: Theme.xs
    modal: false
    focus: false
    closePolicy: Popup.CloseOnPressOutsideParent

    // Up while the field is typed in and has something to search for.
    function sync() {
        if (field.activeFocus && field.text !== "")
            open()
        else
            close()
    }
    // A press outside closed it: the operator has moved on, so the field lets go of the keys.
    onClosed: {
        if (field.activeFocus && field.text !== "")
            leaveRequested()
    }
    Connections {
        target: panel.field
        function onActiveFocusChanged() { panel.sync() }
        function onTextChanged() { panel.sync() }
    }
}
