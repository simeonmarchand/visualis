import QtQuick
import Visualis.Ui

// Smaller or Larger thumbnails in a menu (#570). It does what that button of `control` does.
VMenuItem {
    required property ThumbnailSizeControl control
    property bool grows: false

    text: grows ? "Larger thumbnails" : "Smaller thumbnails"
    enabled: grows ? control.canGrow : control.canShrink
    onTriggered: grows ? control.grow() : control.shrink()
}
