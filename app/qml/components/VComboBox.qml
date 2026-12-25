pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// A compact dropdown on dark panels: chevron, a check on the chosen row, and an elevated popup.
ComboBox {
    id: combo
    implicitHeight: 28
    leftPadding: Theme.sm + 2
    rightPadding: 26
    topPadding: 0
    bottomPadding: 0
    font: Theme.fontBody
    hoverEnabled: true
    opacity: enabled ? 1.0 : Theme.disabledOpacity

    indicator: VIcon {
        x: combo.width - width - Theme.sm
        y: (combo.height - height) / 2
        name: "chevron-down"
        size: 14
        color: !combo.enabled ? Theme.textTertiary
             : (combo.hovered || combo.pressed ? Theme.textPrimary : Theme.textSecondary)
    }

    contentItem: Text {
        text: combo.displayText
        font: combo.font
        color: !combo.enabled ? Theme.textTertiary
             : (combo.currentIndex >= 0 ? Theme.textPrimary : Theme.textSecondary)
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        radius: Theme.radiusSm
        color: combo.down ? Theme.bgSurfacePressed : (combo.hovered ? Theme.bgSurfaceHover : Theme.bgPanel)
        border.width: 1
        border.color: combo.pressed ? Theme.accent : (combo.hovered ? Theme.borderStrong : Theme.borderDefault)

        Behavior on color {
            ColorAnimation {
                duration: Theme.durationFast
                easing.type: Theme.easingType
            }
        }
    }

    delegate: ItemDelegate {
        id: comboItem
        required property var modelData
        required property int index
        readonly property bool selected: combo.currentIndex === index
        readonly property string labelText: combo.textRole !== "" && modelData && typeof modelData === "object"
            ? String(modelData[combo.textRole] ?? "") : String(modelData ?? "")

        width: ListView.view ? ListView.view.width : Math.max(160, combo.width - Theme.sm)
        height: 28
        padding: 0
        hoverEnabled: true
        highlighted: combo.highlightedIndex === index

        contentItem: RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.sm
            anchors.rightMargin: Theme.sm
            spacing: Theme.xs + 2

            VIcon {
                visible: comboItem.selected
                name: "check"
                size: 13
                color: Theme.accent
                Layout.alignment: Qt.AlignVCenter
            }

            Text {
                Layout.fillWidth: true
                text: comboItem.labelText
                font: comboItem.selected ? Theme.fontBodyMedium : Theme.fontBody
                color: comboItem.selected || comboItem.highlighted ? Theme.textPrimary : Theme.textSecondary
                elide: Text.ElideRight
                verticalAlignment: Text.AlignVCenter
            }
        }

        background: Rectangle {
            radius: Theme.radiusSm
            color: comboItem.selected ? Theme.accentMuted
                 : (comboItem.highlighted ? Theme.bgSurfaceHover : "transparent")
        }
    }

    popup: Popup {
        id: popupBox
        x: Math.min(0, combo.width - width)
        y: combo.height + 2
        width: Math.max(combo.width, 140)
        implicitHeight: Math.min(260, popupList.contentHeight + topPadding + bottomPadding)
        margins: Theme.sm
        padding: Theme.xs

        // While the popup is open, Main ignores the output keys, so the Esc that closes the popup
        // doesn't clear the screen (#449).
        CountsAsOpen {
            open: popupBox.visible
            window: combo.Window.window
            onLeftOpen: popupBox.close()   // picks nothing
        }
        // The popup closes on the first click of a double-click on an entry, so the second click
        // would land on whatever is under it, such as a slide tile (#490).
        SecondClickGuard { popup: popupBox }
        // A combo box with focus handles Esc and the arrow keys itself. A combo box without focus
        // can't. One example is a NoFocus picker in Show that leaves the keys to the slides. Its
        // popup takes the focus so that it gets the Esc. When the user presses a focusable combo
        // box, the combo box gets the focus before the popup opens.
        focus: !combo.activeFocus

        contentItem: ListView {
            id: popupList
            clip: true
            implicitHeight: contentHeight
            model: popupBox.visible ? combo.delegateModel : null
            currentIndex: combo.highlightedIndex
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: VScrollBar {}
        }

        background: Rectangle {
            radius: Theme.radiusMd
            color: Theme.bgElevated
            border.width: 1
            border.color: Theme.borderDefault
        }
    }
}
