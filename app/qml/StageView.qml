pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Draws any stage template (#140, plan 5.5) from LiveState, owning no state of its own: each
// region shows its source in its frame and style, shrinking its text to fit between minSize
// and maxSize. Cleared audience text stays here, dimmed, so singers don't lose their place.
Item {
    id: root

    // {id, source, style} for each region, in drawing order: StageLayout.regions by default.
    property var regions: []

    property string clockText

    // Text by source name to draw instead of LiveState's, for the template editor (#161).
    // The clock stays live.
    property var sampleTexts: null

    // What `source` shows now. The message line isn't in LiveState yet (plan 3.3),
    // and a source this version doesn't know shows nothing. Keep in step with stageDraws() in
    // core/template/template.cpp, which falls back to Default when a template draws nothing.
    function textFor(source: string): string {
        if (root.sampleTexts && source !== "clock")
            return root.sampleTexts[source] ?? ""
        switch (source) {
        case "current_slide":
            return LiveState.currentText
        case "next_slide":
            // Not nextText === "": a blank slide (an intro) is empty too.
            return !LiveState.hasSlide ? ""
                 : LiveState.slideIndex + 1 < LiveState.slideCount ? LiveState.nextText : "(end of song)"
        case "item_title":   // the header line: the title and where in it the slide is
            return LiveState.hasSlide
                   ? LiveState.songTitle + "   " + (LiveState.slideIndex + 1) + " / " + LiveState.slideCount
                   : LiveState.songTitle
        case "group_name":
            return LiveState.groupLabel
        case "clock":
            return root.clockText
        case "notes":
            return LiveState.currentNotes
        default:
            return ""
        }
    }

    Timer {
        interval: 500; running: true; repeat: true; triggeredOnStart: true
        onTriggered: root.clockText = Qt.formatTime(new Date(), "h:mm:ss")
    }

    Repeater {
        model: root.regions

        delegate: Item {
            id: region
            required property var modelData
            readonly property string regionId: modelData.id
            readonly property string source: modelData.source
            readonly property regionStyle textStyle: modelData.style
            // Slide text wraps; a title, group or clock stays on one line.
            readonly property bool wraps: ["current_slide", "next_slide", "notes", "message"].includes(source)
            // The group name sits on a pill in the group's color, as the operator's slides show it.
            readonly property bool onPill: source === "group_name"
            readonly property real pillPadding: onPill ? root.height * 0.015 : 0
            readonly property int targetPixelSize: Math.max(1, Math.round(root.height * textStyle.maxSize))

            x: root.width * textStyle.frame.x
            y: root.height * textStyle.frame.y
            width: root.width * textStyle.frame.width
            height: root.height * textStyle.frame.height
            visible: source !== ""

            Rectangle {
                objectName: "stagePill_" + region.regionId
                visible: region.onPill && label.text !== ""
                color: LiveState.groupColor !== "" ? LiveState.groupColor : "#555"
                radius: root.height * 0.01
                height: parent.height
                width: Math.min(parent.width, label.contentWidth + 2 * region.pillPadding)
                x: region.textStyle.horizontalAlignment === Text.AlignLeft ? 0
                 : region.textStyle.horizontalAlignment === Text.AlignRight ? parent.width - width
                 : (parent.width - width) / 2
            }

            Text {
                id: label
                objectName: "stageText_" + region.regionId
                anchors.fill: parent
                anchors.leftMargin: region.pillPadding
                anchors.rightMargin: region.pillPadding
                text: root.textFor(region.source)
                opacity: (region.source === "current_slide" && LiveState.textCleared ? 0.35 : 1) * region.textStyle.opacity
                horizontalAlignment: region.textStyle.horizontalAlignment
                verticalAlignment: region.textStyle.verticalAlignment
                textFormat: Text.PlainText
                wrapMode: region.wraps ? Text.WordWrap : Text.NoWrap
                // Shrink to fit the frame; at the smallest size, elide rather than overflow.
                fontSizeMode: Text.Fit
                font.pixelSize: region.targetPixelSize
                minimumPixelSize: Math.max(1, Math.round(root.height * region.textStyle.minSize))
                elide: Text.ElideRight
                font.family: region.textStyle.fontFamily !== "" ? region.textStyle.fontFamily : Application.font.family
                font.weight: region.textStyle.weight
                font.italic: region.textStyle.italic
                font.underline: region.textStyle.underline
                font.strikeout: region.textStyle.strikeout
                font.capitalization: region.textStyle.capitalization
                font.letterSpacing: region.targetPixelSize * region.textStyle.letterSpacing
                lineHeight: region.textStyle.lineHeight
                color: region.textStyle.color
                style: region.textStyle.outline.width > 0 ? Text.Outline : Text.Normal
                styleColor: region.textStyle.outline.color
            }

            Text {
                objectName: "stageCleared_" + region.regionId
                visible: region.source === "current_slide" && LiveState.hasSlide && LiveState.textCleared
                anchors.right: parent.right
                anchors.top: parent.top
                text: "TEXT CLEARED"
                color: "#e0b040"
                font.pixelSize: Math.round(root.height * 0.035)
                font.weight: Font.Bold
            }
        }
    }
}
