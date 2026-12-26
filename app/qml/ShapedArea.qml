import QtQuick

// The part of its parent that a template of shape `aspect` is drawn in (#437, #603): centered, as large as fits and in
// whole pixels, so that text stays sharp. With no shape it is the whole parent. It doesn't clip.
Item {
    id: root

    // The template's width / height, or 0 for no shape.
    property real aspect: 0
    // The width / height of what the parent stands for. A preview can have another shape than its output. The area then
    // takes the same share of the preview as of the output, so it is stretched as the rest of the picture is.
    property real viewAspect: parent ? parent.width / parent.height : 0
    readonly property bool shaped: aspect > 0

    // Returns `whole`, or the part of it that a `ratio` below 1 gives.
    function part(whole: real, ratio: real): real {
        // The small amount rounds a half pixel up even if the ratio came out a little low.
        return root.shaped && ratio < 1 ? Math.round(whole * ratio + 1e-6) : whole
    }

    width: parent ? part(parent.width, aspect / viewAspect) : 0
    height: parent ? part(parent.height, viewAspect / aspect) : 0
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
}
