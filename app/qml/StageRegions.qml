pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Effects
import Visualis.Ui

// Draws a stage template's regions (#140, plan 5.5) from what it's given, owning no state of
// its own: each region shows its source in its frame and style, shrinking its text to fit
// between minSize and maxSize, on its box fill and with its shadow (#390), as the audience
// draws them. StageView feeds it LiveState; the template editor (#161) feeds
// it sample text. Only the clock is its own.
Item {
    id: root

    // {id, source, style} for each region, in drawing order.
    property var regions: []
    // Text by source name ("current_slide"). A source missing here, or one this version
    // doesn't know, shows nothing.
    property var texts: ({})
    property string groupColor
    property bool hasSlide
    // Cleared audience text stays here, dimmed, so singers don't lose their place.
    property bool textCleared

    property string clockText
    // Draws region frameOverrideRegionId at frameOverride instead of its own frame; an empty
    // rect is none.
    property string frameOverrideRegionId
    property rect frameOverride: Qt.rect(0, 0, 0, 0)

    function textFor(source: string): string {
        return source === "clock" ? root.clockText : root.texts[source] ?? ""
    }

    // The header line: the title and where in it the slide is ("Amazing Grace   3 / 8").
    function titleLine(title: string, position: int, count: int): string {
        return title + "   " + position + " / " + count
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
            // Cleared audience text dims here, its fill with it.
            readonly property real dim: source === "current_slide" && root.textCleared ? 0.35 : 1
            // The fill's padding, kept small enough to leave the text some room.
            readonly property real padPx: textStyle.fill.enabled
                ? Math.min(Math.round(root.height * textStyle.fill.padding), Math.floor(Math.max(0, Math.min(width, height) - 2) / 2))
                : 0
            readonly property rect frame: regionId === root.frameOverrideRegionId
                                          && root.frameOverride.width > 0 && root.frameOverride.height > 0
                                          ? root.frameOverride : textStyle.frame

            x: root.width * frame.x
            y: root.height * frame.y
            width: root.width * frame.width
            height: root.height * frame.height
            visible: source !== ""

            Rectangle {
                objectName: "stageFill_" + region.regionId
                anchors.fill: parent
                visible: region.textStyle.fill.enabled && label.text !== ""
                color: region.textStyle.fill.color
                opacity: region.dim * region.textStyle.opacity * region.textStyle.fill.opacity
                radius: Math.round(root.height * region.textStyle.fill.radius)
            }

            // The pill and the text, drawn through the shadow when there is one.
            Item {
                id: content
                anchors.fill: parent
                anchors.margins: region.padPx
                visible: !region.textStyle.shadow.enabled

                Rectangle {
                    objectName: "stagePill_" + region.regionId
                    visible: region.onPill && label.text !== ""
                    color: Theme.groupFill(root.groupColor)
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
                    opacity: region.dim * region.textStyle.opacity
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
            }

            MultiEffect {
                objectName: "stageShadow_" + region.regionId
                visible: region.textStyle.shadow.enabled
                source: content
                anchors.fill: content
                shadowEnabled: true
                shadowColor: region.textStyle.shadow.color
                shadowOpacity: region.textStyle.shadow.opacity
                shadowBlur: region.textStyle.shadow.blur
                shadowHorizontalOffset: root.height * region.textStyle.shadow.offset
                shadowVerticalOffset: root.height * region.textStyle.shadow.offset
                autoPaddingEnabled: true
            }

            Text {
                objectName: "stageCleared_" + region.regionId
                visible: region.source === "current_slide" && root.hasSlide && root.textCleared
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
