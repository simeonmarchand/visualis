import QtQuick
import QtQuick.Layouts

// A fraction of the output, shown and typed as a percentage in tenths of a percent.
VStepper {
    id: field
    required property real fraction
    signal fractionEdited(real fraction)
    from: 0
    to: 100
    stepSize: 0.5
    decimals: 1
    suffix: "%"
    value: field.fraction * 100
    onValueEdited: v => field.fractionEdited(v / 100)
    Layout.preferredWidth: 110
}
