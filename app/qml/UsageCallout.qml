import Visualis.Ui

// What a delete dialog says about the things that use the item, and what the delete does to them.
VCallout {
    property var users: []         // the names of what was found
    property bool unchecked: false // some of the library couldn't be read, so more may use it (#610)
    // What the delete does to them, as a sentence. It can also follow "If something does, ", with a small first letter.
    property string consequence: "Nothing will show in its place."
    required property string unusedText

    tone: users.length > 0 || unchecked ? "danger" : "neutral"
    icon: users.length > 0 || unchecked ? "alert-triangle" : ""
    text: users.length > 0
          ? "It's used by " + users.join(", ") + ". " + consequence
            + (unchecked ? " Visualis couldn't check what else uses it." : "")
          : unchecked ? "Visualis couldn't check what uses it. If something does, " + consequence.charAt(0).toLowerCase() + consequence.slice(1)
                      : unusedText
}
