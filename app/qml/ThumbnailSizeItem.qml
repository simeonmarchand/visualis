import QtQuick
import Visualis.Ui

// The Smaller or Larger thumbnails item in a menu (#570). It does the same as that button of `control`.
VMenuItem {
    required property ThumbnailSizeControl control
    property bool grows: false

    text: grows ? "Larger thumbnails" : "Smaller thumbnails"
    enabled: grows ? control.canGrow : control.canShrink
    onTriggered: grows ? control.grow() : control.shrink()
}
