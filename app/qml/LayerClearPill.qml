pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A button that clears a layer of the live output, or covers it. It is red while its layer is on. The
// right rail has one for each layer, and the toolbar has Clear All (#582).
AbstractButton {
    id: pill
    property string labelText: ""
    property string shortcutHint: ""
    property bool layerActive: false
    // The word on a badge that replaces the dot, such as BLACK. Empty shows the dot.
    property string tag: ""
    property color idleLabelColor: Theme.textTertiary

    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    implicitHeight: 32
    leftPadding: Theme.sm
    rightPadding: Theme.sm
    topPadding: 0
    bottomPadding: 0
    Layout.fillWidth: true

    readonly property color fillColor: {
        if (layerActive) {
            if (down)
                return Theme.dangerPressed
            return hovered ? Qt.alpha(Theme.danger, 0.28) : Theme.dangerMuted
        }
        if (down)
            return Theme.bgSurfacePressed
        return hovered ? Theme.bgSurfaceHover : Theme.bgSurface
    }

    contentItem: RowLayout {
        spacing: Theme.xs + 1

        VBadge {
            objectName: pill.objectName + "Tag"
            visible: pill.tag !== ""
            text: pill.tag
        }

        Rectangle {
            visible: pill.tag === ""
            Layout.preferredWidth: 6
            Layout.preferredHeight: 6
            radius: Theme.radiusPill
            color: pill.layerActive ? Theme.danger : Theme.textTertiary
            opacity: pill.layerActive ? 1.0 : 0.45
            Layout.alignment: Qt.AlignVCenter
        }

        Text {
            Layout.fillWidth: true
            text: pill.labelText
            font.pixelSize: Theme.fontSizeCaption
            font.weight: pill.layerActive ? Font.DemiBold : Font.Medium
            color: pill.layerActive ? Theme.textPrimary : (pill.hovered ? Theme.textSecondary : pill.idleLabelColor)
            elide: Text.ElideRight
            verticalAlignment: Text.AlignVCenter
        }

        Text {
            visible: pill.shortcutHint !== ""
            text: pill.shortcutHint
            font: Theme.fontMonoCaption
            color: pill.layerActive ? Theme.textSecondary : Theme.textTertiary
            verticalAlignment: Text.AlignVCenter
        }
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: pill.fillColor
        border.width: 1
        border.color: pill.layerActive ? Theme.danger : (pill.hovered ? Theme.borderStrong : Theme.borderSubtle)

        Behavior on color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }
        Behavior on border.color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }
    }
}
