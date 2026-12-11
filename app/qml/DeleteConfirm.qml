import QtQuick
import Visualis.Ui

// The question before a delete: a ConfirmDialog with the trash icon and a red Delete button,
// so every delete in the app asks the same way. Callers set the title and message.
ConfirmDialog {
    iconName: "trash"
    iconColor: Theme.danger
    acceptText: "Delete"
    acceptIcon: "trash"
    acceptVariant: "danger"
}
