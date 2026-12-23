import QtQuick
import QtQuick.Layouts

// A length of up to a day, set in minutes and seconds. Like VStepper, it emits secondsEdited and
// the caller sets `seconds`.
RowLayout {
    id: field

    required property int seconds
    // Object names for the two steppers.
    property string minutesName: ""
    property string secondsName: ""

    signal secondsEdited(int seconds)
    // Either stepper can emit this. See VStepper.
    signal typedTextChanged(string problem)

    spacing: Theme.sm

    VStepper {
        objectName: field.minutesName
        from: 0
        to: 24 * 60
        typedTo: 99999   // the caller refuses more than a day with a reason, so it isn't cut to a day
        suffix: " min"
        value: Math.floor(field.seconds / 60)
        onValueEdited: v => field.secondsEdited(v * 60 + field.seconds % 60)
        onTypedTextChanged: problem => field.typedTextChanged(problem)
    }
    VStepper {
        objectName: field.secondsName
        from: 0
        to: 59
        typedTo: 24 * 60 * 60   // 90 is 1 min 30 s
        suffix: " s"
        value: field.seconds % 60
        onValueEdited: v => field.secondsEdited(Math.floor(field.seconds / 60) * 60 + v)
        onTypedTextChanged: problem => field.typedTextChanged(problem)
    }
}
