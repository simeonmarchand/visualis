pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A button that clears a layer of the live output, or covers it. It is red while its layer is on. The
// right rail has one for each layer, and the toolbar has Clear All (#582).
AbstractButton {
    id: pill
    property string shortcutHint: ""
    property bool layerActive: false
    // The word on the badge that replaces the dot, such as BLACK. If it is empty, the button shows the dot.
    property string tag: ""
    // The widest `tag` this button can show. The button uses it to keep one width in every state, and
    // centers its content. If it is empty, the button reserves no space.
    property string reservedTag: ""
    property color idleLabelColor: Theme.textTertiary

    hoverEnabled: true
    focusPolicy: Qt.NoFocus
    implicitHeight: 32
    leftPadding: Theme.sm
    rightPadding: Theme.sm
    topPadding: 0
    bottomPadding: 0
    implicitWidth: implicitContentWidth + leftPadding + rightPadding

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

    contentItem: Item {
        // The lit label is bolder, so it is wider than the unlit one.
        readonly property real reservedWidth: pill.reservedTag === "" ? 0
            : Math.ceil(widestTag.implicitWidth) + row.spacing + Math.ceil(widestLabel.implicitWidth)
        implicitWidth: Math.max(row.implicitWidth, reservedWidth)
        implicitHeight: row.implicitHeight

        VBadge {
            id: widestTag
            visible: false
            text: pill.reservedTag
        }
        Text {
            id: widestLabel
            visible: false
            text: pill.text
            font.pixelSize: Theme.fontSizeCaption
            font.weight: Font.DemiBold
        }

        RowLayout {
            id: row
            anchors.horizontalCenter: parent.horizontalCenter
            height: parent.height
            width: pill.reservedTag !== "" ? Math.min(implicitWidth, parent.width) : parent.width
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
                text: pill.text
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
