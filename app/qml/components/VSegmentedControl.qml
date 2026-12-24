pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Apple-style recessed segmented control with sliding active indicator (spec §5).
// Accepts a list of strings or of objects with these keys: text or label, icon or iconName, value,
// tooltip, objectName.
Item {
    id: root

    property var model: []
    property int currentIndex: 0
    property bool compact: false
    property int segmentFocusPolicy: Qt.TabFocus
    property color containerColor: Theme.bgWindow

    focusPolicy: Qt.NoFocus
    activeFocusOnTab: false

    readonly property int count: Array.isArray(model) ? model.length : 0
    readonly property var currentValue: {
        if (!Array.isArray(model) || currentIndex < 0 || currentIndex >= model.length)
            return undefined
        const entry = model[currentIndex]
        if (entry !== null && typeof entry === "object" && Object.prototype.hasOwnProperty.call(entry, "value"))
            return entry.value
        return entry
    }

    signal activated(int index)

    property bool _ready: false

    Component.onCompleted: _ready = true

    implicitHeight: compact ? 26 : 30
    implicitWidth: segmentRow.implicitWidth + 4

    function _labelFor(entry: var): string {
        if (typeof entry === "string")
            return entry
        if (entry !== null && typeof entry === "object")
            return String(entry.text ?? entry.label ?? "")
        return ""
    }

    function _iconFor(entry: var): string {
        if (entry !== null && typeof entry === "object")
            return String(entry.icon ?? entry.iconName ?? "")
        return ""
    }

    function _tooltipFor(entry: var): string {
        if (entry !== null && typeof entry === "object")
            return String(entry.tooltip ?? "")
        return ""
    }

    Rectangle {
        id: track
        anchors.fill: parent
        radius: Theme.radiusMd
        color: root.containerColor
        border.width: 1
        border.color: Theme.borderSubtle

        Item {
            id: innerArea
            anchors.fill: parent
            anchors.margins: 2

            readonly property Item activeSegment: root.currentIndex >= 0 && root.currentIndex < repeater.count
                ? repeater.itemAt(root.currentIndex) : null

            Rectangle {
                id: indicator
                visible: innerArea.activeSegment !== null
                y: 0
                height: innerArea.height
                x: innerArea.activeSegment ? innerArea.activeSegment.x : 0
                width: innerArea.activeSegment ? innerArea.activeSegment.width : 0
                radius: Theme.radiusSm
                color: Theme.bgSurfaceHover
                border.width: 1
                border.color: Theme.borderDefault

                Behavior on x {
                    enabled: root._ready
                    NumberAnimation {
                        duration: Theme.durationNormal
                        easing.type: Theme.easingType
                    }
                }

                Behavior on width {
                    enabled: root._ready
                    NumberAnimation {
                        duration: Theme.durationNormal
                        easing.type: Theme.easingType
                    }
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.leftMargin: 1
                    anchors.rightMargin: 1
                    anchors.topMargin: 1
                    height: 1
                    radius: Theme.radiusSm
                    color: Theme.innerHighlight
                }
            }

            RowLayout {
                id: segmentRow
                anchors.fill: parent
                spacing: 0

                Repeater {
                    id: repeater
                    model: root.model

                    delegate: AbstractButton {
                        id: segButton
                        required property var modelData
                        required property int index

                        readonly property bool selected: root.currentIndex === index
                        readonly property string labelText: root._labelFor(modelData)
                        readonly property string glyphName: root._iconFor(modelData)
                        readonly property string tipText: root._tooltipFor(modelData)

                        objectName: modelData !== null && typeof modelData === "object" ? String(modelData.objectName ?? "") : ""

                        Accessible.name: labelText || tipText
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        hoverEnabled: true
                        focusPolicy: root.segmentFocusPolicy
                        leftPadding: labelText !== "" ? (root.compact ? Theme.sm : Theme.sm + 2) : Theme.xs + 2
                        rightPadding: leftPadding
                        topPadding: 0
                        bottomPadding: 0
                        implicitWidth: segContent.implicitWidth + leftPadding + rightPadding

                        onClicked: root.activated(segButton.index)

                        contentItem: RowLayout {
                            id: segContent
                            spacing: Theme.xs

                            Item { Layout.fillWidth: true }

                            VIcon {
                                visible: segButton.glyphName !== ""
                                name: segButton.glyphName
                                size: root.compact ? 14 : 15
                                color: segButton.selected || segButton.hovered ? Theme.textPrimary : Theme.textSecondary
                            }

                            Text {
                                visible: segButton.labelText !== ""
                                text: segButton.labelText
                                font: Theme.fontBodyMedium
                                color: segButton.selected || segButton.hovered ? Theme.textPrimary : Theme.textSecondary
                            }

                            Item { Layout.fillWidth: true }
                        }

                        background: Rectangle {
                            radius: Theme.radiusSm
                            color: "transparent"
                            border.width: segButton.visualFocus ? 1 : 0
                            border.color: segButton.visualFocus ? Theme.accent : "transparent"
                        }

                        VTooltip {
                            visible: segButton.hovered && segButton.tipText !== ""
                            text: segButton.tipText
                        }
                    }
                }
            }
        }
    }
}
