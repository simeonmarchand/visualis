pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// The saved props in the right rail (#376). Clicking a prop puts it on the audience's screen over every
// slide, and clicking it again takes it off. Several can be up at once.
StageList {
    id: root

    model: Props
    itemName: "prop"
    emptyText: "Save a logo or a few words, then click it to keep it on the audience's screen over every slide."
    dialogOpen: propDialog.visible
    onEditRequested: id => propDialog.openFor(id)
    onDeleteRequested: id => {
        if (LiveState.props.upIds.includes(id))
            deleteDialog.ask(id)
        else
            Props.remove(id)
    }

    function addProp() {
        propDialog.openFor("")
    }

    readonly property PropDialog dialog: PropDialog { id: propDialog }

    readonly property DeleteConfirm confirm: DeleteConfirm {
        id: deleteDialog
        objectName: "propDeleteDialog"
        property string propId: ""

        duringService: true
        needed: LiveState.props.upIds.includes(propId)

        function ask(id: string) {
            propId = id
            title = "Delete \"" + Props.fields(id).name + "\"?"
            open()
        }

        onAccepted: Props.remove(propId)

        contentItem: VCallout {
            tone: "danger"
            icon: "alert-triangle"
            text: "It's up now. Deleting it takes it off the audience's screen."
        }
    }

    delegate: StageRow {
        id: row
        required property string propId
        required property string name
        required property bool picture
        required property url file
        // The row's `text` and the model's `text` are both the words.
        required text
        // The picture's file is gone, or this row couldn't load it, so the outputs can't load it either.
        required property string pictureProblem
        readonly property string whyNot: pictureProblem !== "" ? pictureProblem
                                       : thumbnail.status === Image.Error ? "Its picture can't be loaded." : ""

        list: root
        itemId: propId
        up: LiveState.props.upIds.includes(propId)
        problem: whyNot
        upText: "Up"
        upTone: "live"
        onClicked: Commands.run("toggle_prop", propId)
        Accessible.name: name + (up ? ", up" : "")

        Image {
            id: thumbnail
            objectName: "propThumbnail" + row.index
            visible: row.picture && status === Image.Ready
            Layout.preferredWidth: 28
            Layout.preferredHeight: 20
            source: row.file
            sourceSize: Qt.size(56, 40)
            fillMode: Image.PreserveAspectFit
            autoTransform: true
            asynchronous: true
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0

            Text {
                Layout.fillWidth: true
                text: row.name
                textFormat: Text.PlainText
                font.pixelSize: Theme.fontSizeCaption
                font.weight: row.up ? Font.DemiBold : Font.Normal
                color: Theme.textPrimary
                elide: Text.ElideRight
            }
            Text {
                objectName: "propNote" + row.index
                Layout.fillWidth: true
                visible: text !== ""
                text: row.whyNot !== "" ? row.whyNot : row.picture ? "" : row.text.replace(/\n/g, " ")
                textFormat: Text.PlainText
                font: Theme.fontCaption
                color: row.whyNot !== "" ? Theme.warning : Theme.textTertiary
                wrapMode: row.whyNot !== "" ? Text.Wrap : Text.NoWrap
                elide: row.whyNot !== "" ? Text.ElideNone : Text.ElideRight
            }
        }
    }
}
