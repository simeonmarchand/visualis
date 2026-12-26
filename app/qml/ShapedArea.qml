import QtQuick

// The part of its parent that a template of shape `aspect` is drawn in (#437, #603). It is centered and as large as
// fits. It uses whole pixels, so text stays sharp. With no shape, it is the whole parent. It doesn't clip.
Item {
    id: root

    // The template's width divided by its height, or 0 if it has no shape.
    property real aspect: 0
    // The width divided by the height of the output that the parent shows. A preview's shape can differ from its
    // output's. The area then takes the same share of both, so it is stretched like the rest of the picture.
    property real viewAspect: parent ? parent.width / parent.height : 0
    readonly property bool shaped: aspect > 0

    // Returns `whole`, or `ratio` of it when `ratio` is below 1. A ratio that is below 1 only because of rounding, for a
    // view of the template's own shape, gives `whole`.
    function part(whole: real, ratio: real): real {
        // The small amount makes a half pixel round up even when the computed ratio is slightly too low.
        return root.shaped && ratio < 1 - 1e-9 ? Math.round(whole * ratio + 1e-6) : whole
    }

    width: parent ? part(parent.width, aspect / viewAspect) : 0
    height: parent ? part(parent.height, viewAspect / aspect) : 0
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
}
