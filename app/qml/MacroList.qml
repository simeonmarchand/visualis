pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import Visualis.Ui

// The saved macros in the right rail (#428). Clicking one runs its steps.
StageList {
    id: root

    model: Macros
    itemName: "macro"
    emptyText: "Save a few commands, such as a background, a stage layout and a timer, then run them all with one click."
    dialogOpen: macroDialog.visible
    onEditRequested: id => macroDialog.openFor(id)
    onDeleteRequested: id => {
        if (InputMappings.runs("run_macro", id))
            deleteDialog.ask(id)
        else
            Macros.remove(id)
    }

    function addMacro() {
        macroDialog.openFor("")
    }

    readonly property MacroDialog dialog: MacroDialog { id: macroDialog }

    readonly property DeleteConfirm confirm: DeleteConfirm {
        id: deleteDialog
        objectName: "macroDeleteDialog"
        property string macroId: ""

        duringService: true

        function ask(id: string) {
            macroId = id
            title = "Delete \"" + Macros.fields(id).name + "\"?"
            open()
        }

        onAccepted: Macros.remove(macroId)

        contentItem: VCallout {
            tone: "danger"
            icon: "alert-triangle"
            text: "A key or a MIDI cue runs it. The row stays in Settings > Mappings and does nothing."
        }
    }

    delegate: StageRow {
        id: row
        required property string macroId
        required property string name
        required property var steps
        // What's gone from the library, such as a deleted prop. The other steps still run.
        readonly property string whyNot: CommandItems.revision >= 0 ? CommandItems.firstBrokenStep(macroId) : ""
        // What the last click did, for a moment.
        property string result: ""

        list: root
        itemId: macroId
        Accessible.name: "Run " + name
        onClicked: {
            if (secondClick.running)   // a double click runs it once
                return
            secondClick.start()
            result = Commands.run("run_macro", macroId) ? "Ran" : "Nothing to do"
            resultShown.restart()
        }

        Timer {
            id: secondClick
            interval: Application.styleHints.mouseDoubleClickInterval
        }
        Timer {
            id: resultShown
            interval: 2000
            onTriggered: row.result = ""
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0

            Text {
                Layout.fillWidth: true
                text: row.name
                textFormat: Text.PlainText
                font.pixelSize: Theme.fontSizeCaption
                color: Theme.textPrimary
                elide: Text.ElideRight
            }
            Text {
                objectName: "macroNote" + row.index
                Layout.fillWidth: true
                text: row.whyNot !== "" ? row.whyNot : row.steps.map(s => s.title).join(", ")
                textFormat: Text.PlainText
                font: Theme.fontCaption
                color: row.whyNot !== "" ? Theme.warning : Theme.textTertiary
                wrapMode: row.whyNot !== "" ? Text.Wrap : Text.NoWrap
                elide: row.whyNot !== "" ? Text.ElideNone : Text.ElideRight
            }
        }
        VBadge {
            objectName: "macroResult" + row.index
            visible: row.result !== ""
            text: row.result
            tone: "next"
        }
    }
}
