import QtQuick
import Visualis.Ui

// Every button and key that turns an output off or on goes through toggle(). It asks before turning the
// audience output off while the audience sees something live (#580).
LiveQuestionDialog {
    id: dialog

    function toggle(role: string) {
        if (role === "audience" && dialog.needed)
            dialog.open()
        else
            OutputController.toggle(role)
    }

    question: AirQuestions.audienceOffTitle
    details: AirQuestions.audienceOffMessage
    acceptText: "Turn Off"
    onAccepted: OutputController.toggle("audience")
}
