import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// Says that a list in Settings couldn't be read, so the built-in list is used (#610). If the list is damaged,
// it also says how to get the list back, and offers to start over (#612).
VCallout {
    id: root

    required property string message
    required property bool damaged
    signal startOver()

    Layout.fillWidth: true
    tone: "danger"
    icon: "alert-triangle"
    text: message + (damaged ? " Restoring an earlier backup of the library brings yours back (Settings > Backup). If no backup is good, start over." : "")

    VButton {
        objectName: "startOver"
        visible: root.damaged
        text: "Start Over…"
        onClicked: root.startOver()
    }
}
