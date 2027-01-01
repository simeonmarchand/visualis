pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import Visualis.Ui

// Compact search field with leading search icon, inline clear button, and accent focus ring (spec §5).
TextField {
    id: control

    signal cleared()
    FieldFocus.resumesAfterMenu: false

    implicitHeight: 28
    font: Theme.fontBody
    color: Theme.textPrimary
    placeholderTextColor: Theme.textTertiary
    selectionColor: Theme.accentMuted
    selectedTextColor: Theme.textPrimary
    verticalAlignment: TextInput.AlignVCenter
    leftPadding: 28
    rightPadding: control.text !== "" ? 28 : Theme.sm
    topPadding: 0
    bottomPadding: 0
    selectByMouse: true

    background: Rectangle {
        radius: Theme.radiusSm
        color: Theme.bgSurface
        border.width: control.activeFocus ? 1.5 : 1
        border.color: control.activeFocus ? Theme.accent : (control.hovered ? Theme.borderStrong : Theme.borderDefault)

        Behavior on border.color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }
    }

    VIcon {
        anchors.left: parent.left
        anchors.leftMargin: Theme.sm
        anchors.verticalCenter: parent.verticalCenter
        name: "search"
        size: 14
        color: control.activeFocus ? Theme.textPrimary : Theme.textTertiary
    }

    AbstractButton {
        id: clearBtn
        objectName: "clearButton"
        visible: control.text !== ""
        anchors.right: parent.right
        anchors.rightMargin: Theme.xs
        anchors.verticalCenter: parent.verticalCenter
        width: 20
        height: 20
        padding: 0
        hoverEnabled: true
        focusPolicy: Qt.NoFocus

        onClicked: {
            control.clear()
            control.cleared()
        }

        contentItem: Item {
            VIcon {
                anchors.centerIn: parent
                name: "x"
                size: 12
                color: clearBtn.hovered ? Theme.textPrimary : Theme.textSecondary
            }
        }

        background: Rectangle {
            radius: Theme.radiusPill
            color: clearBtn.down ? Theme.bgSurfacePressed : (clearBtn.hovered ? Theme.bgSurfaceHover : "transparent")
        }
    }
}
