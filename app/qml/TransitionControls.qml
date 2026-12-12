import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One layer's transition (#96, plan 5.4): a cut, or a fade of some length. For a template's
// layers in the template editor and a slide's override in the song editor, which passes
// `overridden` (highlighted, with a reset) and `mixed` (selected slides differ).
RowLayout {
    id: controls
    spacing: 6

    required property string label
    // As in the template JSON: {kind: "cut" | "fade", ms}.
    property var transition: ({kind: "cut", ms: 300})
    property bool overridden: false
    property bool mixed: false
    required property int maxMs

    // Only the field that changed, {kind} or {ms}, so a mixed selection keeps the rest.
    signal edited(var change)
    signal resetRequested()

    Label {
        text: controls.label + (controls.mixed ? " (mixed)" : "")
        color: controls.overridden ? Theme.warning : Theme.textPrimary
        font.italic: controls.mixed
        Layout.preferredWidth: 90
    }
    VComboBox {
        id: kind
        objectName: "transitionKind"
        model: [{value: "cut", text: "Cut"}, {value: "fade", text: "Fade"}]
        textRole: "text"
        valueRole: "value"
        // Stays as wide as "Fade" whatever the choice, so the row doesn't shift when the choice
        // changes. VComboBox's implicitWidth follows the current text, and ComboBox.WidestText
        // only measures a TextInput.
        Layout.preferredWidth: Math.ceil(widest.advanceWidth) + leftPadding + rightPadding
        TextMetrics {
            id: widest
            font: kind.font
            text: "Fade"
        }
        currentIndex: indexOfValue(controls.transition.kind ?? "cut")
        onActivated: controls.edited({kind: currentValue})
    }
    VSpinBox {
        id: length
        objectName: "transitionMs"
        enabled: kind.currentValue === "fade"
        // Shrinks so the row fits a narrow panel, as in Theme mode at 1150 to 1280 px.
        Layout.fillWidth: true
        Layout.minimumWidth: 110
        Layout.maximumWidth: implicitWidth
        from: 0
        to: controls.maxMs
        stepSize: 50
        editable: true
        value: controls.transition.ms ?? 300
        textFromValue: v => v + " ms"
        valueFromText: t => parseInt(t)
        onValueModified: controls.edited({ms: value})
    }
    ToolButton {
        objectName: "resetTransition"
        visible: controls.overridden
        text: "↺"
        ToolTip.visible: hovered
        ToolTip.text: "Back to the template's"
        onClicked: controls.resetRequested()
    }
}
