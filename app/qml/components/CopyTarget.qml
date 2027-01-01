import QtQuick
import Visualis.Ui

// Gives a message, such as a banner's, a right-click menu with Copy (#573). Put it over the message.
MenuTarget {
    id: target

    required property string text   // copied whole, even if the message is cut off on screen

    key: "copy:" + target   // the object itself, because two messages can read the same
    menuFor: () => text !== "" ? RightClick.copyMenu(text, target) : null
}
