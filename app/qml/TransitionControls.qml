import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One layer's transition (#96, plan 5.4): a cut, or a fade, dip or push of some length (#414).
// The template editor uses it for a template's layers. The song editor uses it for a slide's
// override and passes `overridden`, which highlights it and adds a reset, and `mixed`, true when
// the selected slides differ. Show mode uses it for the operator's transitions and passes
// `followText` for the choice that sets none.
RowLayout {
    id: controls
    spacing: 6

    required property string label
    property real labelWidth: 90
    // As in the template JSON: {kind: "cut" | "fade" | "dip" | "push", ms}. Kind "" is the
    // `followText` choice.
    property var transition: ({kind: "cut", ms: 300})
    property bool overridden: false
    property bool mixed: false
    required property int maxMs
    // When set, the first choice has kind "" and follows what the slides and templates set.
    property string followText: ""

    // Only the field that changed, {kind} or {ms}, so a mixed selection keeps the rest.
    signal edited(var change)
    signal resetRequested()

    Label {
        text: controls.label + (controls.mixed ? " (mixed)" : "")
        color: controls.overridden ? Theme.warning : Theme.textPrimary
        font.italic: controls.mixed
        Layout.preferredWidth: controls.labelWidth
    }
    VComboBox {
        id: kind
        objectName: "transitionKind"
        model: (controls.followText !== "" ? [{value: "", text: controls.followText}] : []).concat(
            [{value: "cut", text: "Cut"}, {value: "fade", text: "Fade"}, {value: "dip", text: "Dip"},
             {value: "push", text: "Push"}])
        textRole: "text"
        valueRole: "value"
        // Keeps the width of the widest choice, so the row doesn't shift when the choice changes.
        // VComboBox's implicitWidth tracks the current text, and ComboBox.WidestText only
        // measures a TextInput.
        Layout.preferredWidth: Math.ceil(Math.max(...model.map(choice => metrics.advanceWidth(choice.text))))
                               + leftPadding + rightPadding
        FontMetrics {
            id: metrics
            font: kind.font
        }
        currentIndex: indexOfValue(controls.transition.kind ?? "cut")
        onActivated: controls.edited({kind: currentValue})
    }
    VStepper {
        id: length
        objectName: "transitionMs"
        enabled: kind.currentValue !== "cut" && kind.currentValue !== ""
        // This shrinks so the row fits a narrow panel, such as an inspector at 300 px.
        Layout.fillWidth: true
        Layout.minimumWidth: 110
        Layout.maximumWidth: implicitWidth
        from: 0
        to: controls.maxMs
        stepSize: 50
        suffix: " ms"
        value: controls.transition.ms ?? 300
        onValueEdited: v => controls.edited({ms: v})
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
