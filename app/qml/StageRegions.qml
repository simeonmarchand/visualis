pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// Draws a stage template's regions (#140, plan 5.5) from what it's given, owning no state of
// its own: each region shows its source in its frame and style, shrinking its text to fit
// between minSize and maxSize, in a RegionBox with its fill and shadow, the same way the audience
// output draws them (#390). StageView passes it LiveState, and the template editor (#161) passes
// it sample text. StageRegions supplies some content itself. It fills in the clock, in each clock
// box's format (#394), the time in place of {clock} in a stage message (#373), the stage timer (#372),
// and a fixed-text box's text (#395). It draws the template's background color behind the boxes (#395). A picture box
// shows a slide image or the audience mirror (#392). It draws the Component that `imageViews` gives
// for its source, at the audience's shape. With no Component, it shows its text, as the editor does.
Item {
    id: root

    // {id, source, style, clockFormat, text, wraps, onPill, dimsWhenCleared} for each region, in
    // drawing order, from stageRegionMaps.
    property var regions: []
    // The template's background color (#395).
    property color backgroundColor: "black"
    // The layout's width / height (#437). It is drawn whole, as large as fits, in the middle, with the
    // background color around it. 0 fills the view.
    property real layoutAspect: 0
    // Text by source name ("current_slide"). A source missing here, or one this version
    // doesn't know, shows nothing.
    property var texts: ({})
    // Group color for each source drawn on a group pill, keyed by source name.
    property var groupColors: ({})
    // What each picture source draws, as a Component keyed by source name. A missing or null
    // Component draws the source's text instead.
    property var imageViews: ({})
    // The audience output's width divided by its height. Picture boxes draw at this shape.
    property real slideAspect: 16 / 9
    property bool hasSlide
    // Cleared audience text stays here, dimmed, so singers don't lose their place.
    property bool textCleared

    // The stage timer's text (#372), for the Timer boxes and {timer}, and whether the timer is counting.
    property string timerText
    property bool timerCounting

    // The time the clock boxes and {clock} show.
    property date now: new Date()
    // Draws region frameOverrideRegionId at frameOverride instead of its own frame; an empty
    // rect is none.
    property string frameOverrideRegionId
    property rect frameOverride: Qt.rect(0, 0, 0, 0)

    // The header line: the title and where in it the slide is ("Amazing Grace   3 / 8").
    function titleLine(title: string, position: int, count: int): string {
        return title + "   " + position + " / " + count
    }

    // The items that the picture boxes draw now, one for each box.
    function pictures(): var {
        const items = []
        for (let i = 0; i < boxes.count; ++i) {
            const picture = root.pictureIn(boxes.itemAt(i))
            if (picture)
                items.push(picture)
        }
        return items
    }
    function pictureIn(box: var): var { return box?.picture ?? null }

    Timer {
        // While a timer counts, this runs often enough that the text never skips a second.
        interval: root.timerCounting ? 100 : 500
        running: true; repeat: true; triggeredOnStart: true
        onTriggered: root.now = new Date()
    }

    Rectangle {
        objectName: "stageBackground"
        anchors.fill: parent
        color: root.backgroundColor
    }

    // The layout's own area (#437). The boxes, and every measure in them, are shares of it, not of the view.
    Item {
        id: layout
        objectName: "stageLayout"
        readonly property bool shaped: root.layoutAspect > 0
        width: shaped ? Math.round(Math.min(root.width, root.height * root.layoutAspect)) : root.width
        height: shaped ? Math.round(Math.min(root.height, root.width / root.layoutAspect)) : root.height
        x: shaped ? Math.round((root.width - width) / 2) : 0
        y: shaped ? Math.round((root.height - height) / 2) : 0
        clip: shaped   // the layout's edge cuts a box off as the screen's edge does

        Repeater {
            id: boxes
            model: root.regions

            delegate: Item {
                id: region
                required property var modelData
                property alias picture: image.item
                readonly property string regionId: modelData.id
                readonly property string source: modelData.source
                readonly property regionStyle textStyle: modelData.style
                readonly property clockFormat clockFormat: modelData.clockFormat
                readonly property string fixedText: modelData.text ?? ""
                readonly property bool wraps: modelData.wraps ?? false
                // Draw a group name on a pill in the group's color, the way the operator's slides show it.
                readonly property bool onPill: modelData.onPill ?? false
                // A box that shows the live slide keeps cleared audience text, dimmed with its fill.
                readonly property bool dimsWhenCleared: modelData.dimsWhenCleared ?? false
                // The Component a picture source draws. Null draws its text.
                readonly property Component imageView: root.imageViews[source] ?? null
                readonly property real pillPadding: onPill ? layout.height * 0.015 : 0
                readonly property color pillFill: Theme.groupFill(root.groupColors[source] ?? "")
                readonly property int targetPixelSize: Math.max(1, Math.round(layout.height * textStyle.maxSize))
                readonly property rect frame: regionId === root.frameOverrideRegionId
                                              && root.frameOverride.width > 0 && root.frameOverride.height > 0
                                              ? root.frameOverride : textStyle.frame

                x: layout.width * frame.x
                y: layout.height * frame.y
                width: layout.width * frame.width
                height: layout.height * frame.height
                visible: source !== ""

                // Where an item `w` wide or `h` high sits in a space `space` wide or high, by the
                // region's alignment. The space is the fill's inside, inset by its padding.
                function alignedX(w: real, space: real): real {
                    return textStyle.horizontalAlignment === Text.AlignLeft ? 0
                         : textStyle.horizontalAlignment === Text.AlignRight ? space - w
                         : (space - w) / 2
                }
                function alignedY(h: real, space: real): real {
                    return textStyle.verticalAlignment === Text.AlignTop ? 0
                         : textStyle.verticalAlignment === Text.AlignBottom ? space - h
                         : (space - h) / 2
                }

                RegionBox {
                    id: box
                    anchors.fill: parent
                    textStyle: region.textStyle
                    outputHeight: layout.height
                    dim: region.dimsWhenCleared && root.textCleared ? 0.35 : 1
                    hasContent: image.active || label.text !== ""
                    fillName: "stageFill_" + region.regionId
                    strokeName: "stageStroke_" + region.regionId
                    boxShadowName: "stageBoxShadow_" + region.regionId
                    shadowName: "stageShadow_" + region.regionId

                    Rectangle {
                        objectName: "stagePill_" + region.regionId
                        visible: region.onPill && label.text !== ""
                        color: region.pillFill
                        radius: layout.height * 0.01
                        height: parent.height
                        width: Math.min(parent.width, label.contentWidth + 2 * region.pillPadding)
                        x: region.alignedX(width, parent.width)
                    }

                    // The slide at the audience's shape, as large as fits, placed by the region's alignment.
                    Loader {
                        id: image
                        objectName: "stageImage_" + region.regionId
                        active: region.imageView !== null
                        sourceComponent: region.imageView
                        width: Math.min(parent.width, parent.height * root.slideAspect)
                        height: width / root.slideAspect
                        x: region.alignedX(width, parent.width)
                        y: region.alignedY(height, parent.height)
                        opacity: box.contentOpacity
                    }

                    Text {
                        id: label
                        objectName: "stageText_" + region.regionId
                        visible: !image.active
                        anchors.fill: parent
                        anchors.leftMargin: region.pillPadding
                        anchors.rightMargin: region.pillPadding
                        text: region.source === "clock" ? region.clockFormat.format(root.now)
                            : region.source === "timer" ? root.timerText
                            : region.source === "fixed_text" ? region.fixedText
                            : region.source === "message"
                              ? StageMessages.fillIn(root.texts.message ?? "", region.clockFormat.format(root.now), root.timerText)
                            : root.texts[region.source] ?? ""
                        opacity: box.contentOpacity
                        horizontalAlignment: region.textStyle.horizontalAlignment
                        verticalAlignment: region.textStyle.verticalAlignment
                        textFormat: Text.PlainText
                        wrapMode: region.wraps ? Text.WordWrap : Text.NoWrap
                        // Shrink the text to fit the frame. At the smallest size, elide the text instead of overflowing.
                        fontSizeMode: Text.Fit
                        font.pixelSize: region.targetPixelSize
                        minimumPixelSize: Math.max(1, Math.round(layout.height * region.textStyle.minSize))
                        elide: Text.ElideRight
                        font.family: region.textStyle.fontFamily !== "" ? region.textStyle.fontFamily : Application.font.family
                        font.weight: region.textStyle.weight
                        font.italic: region.textStyle.italic
                        font.underline: region.textStyle.underline
                        font.strikeout: region.textStyle.strikeout
                        font.capitalization: region.textStyle.capitalization
                        font.letterSpacing: region.targetPixelSize * region.textStyle.letterSpacing
                        lineHeight: region.textStyle.lineHeight
                        // A label on a pill picks dark or light text from the pill's fill, like the operator UI's slide labels (#379).
                        // A template's outline can lower that contrast, so a label on a pill has no outline.
                        color: region.onPill ? Theme.textOn(region.pillFill) : region.textStyle.color
                        style: !region.onPill && region.textStyle.outline.width > 0 ? Text.Outline : Text.Normal
                        styleColor: region.textStyle.outline.color
                    }
                }

                Text {
                    objectName: "stageCleared_" + region.regionId
                    visible: region.dimsWhenCleared && root.hasSlide && root.textCleared
                    anchors.right: parent.right
                    anchors.top: parent.top
                    text: "TEXT CLEARED"
                    color: "#e0b040"
                    font.pixelSize: Math.round(layout.height * 0.035)
                    font.weight: Font.Bold
                }
            }
        }
    }
}
