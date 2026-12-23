pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Shows the performance statistics (#425) in the top left corner of an output. OutputPicture loads it
// only while they're on.
Item {
    id: root
    required property Item picture
    required property bool textChanging

    OutputMeter {
        id: meter
        picture: root.picture
        player: BackgroundPlayer
        textChanging: root.textChanging
    }

    Rectangle {
        objectName: "performancePanelBox"
        x: root.height * 0.02
        y: x
        width: text.width + text.font.pixelSize
        height: text.height + text.font.pixelSize * 0.6
        radius: text.font.pixelSize * 0.3
        color: "#d9000000"
        border.color: "#80ffffff"   // so the box shows on black

        Text {
            id: text
            objectName: "performanceText"
            anchors.centerIn: parent
            text: meter.lines.join("\n")
            textFormat: Text.PlainText
            color: "white"
            // The text is small on a projector and still readable in a small window.
            font.pixelSize: Math.max(11, Math.round(root.height * 0.022))
            font.features: ({ "tnum": 1 })   // digits of one width, so the text doesn't jitter
        }
    }
}
