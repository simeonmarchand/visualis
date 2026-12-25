import Visualis.Ui

// What a delete dialog says about the things that use the item, since nothing will show in its place.
VCallout {
    property var users: []         // the names of what was found
    property bool unchecked: false // some of the library couldn't be read, so more may use it (#610)
    required property string unusedText

    tone: users.length > 0 || unchecked ? "danger" : "neutral"
    icon: users.length > 0 || unchecked ? "alert-triangle" : ""
    text: users.length > 0
          ? "It's used by " + users.join(", ") + ". Nothing will show in its place."
            + (unchecked ? " Visualis couldn't check what else uses it." : "")
          : unchecked ? "Visualis couldn't check what uses it. If something does, nothing will show in its place."
                      : unusedText
}
