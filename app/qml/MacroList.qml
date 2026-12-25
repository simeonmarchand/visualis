pragma ComponentBehavior: Bound

import QtQuick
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
        const mapped = InputMappings.runs("run_macro", id)
        if (mapped === false)
            Macros.remove(id)
        else
            deleteDialog.ask(id, mapped === undefined)
    }

    function addMacro() {
        macroDialog.openFor("")
    }

    readonly property MacroDialog dialog: MacroDialog { id: macroDialog }

    readonly property DeleteConfirm confirm: DeleteConfirm {
        id: deleteDialog
        objectName: "macroDeleteDialog"
        property string macroId: ""
        property bool unchecked: false   // the mappings couldn't be read

        duringService: true

        function ask(id: string, unchecked: bool) {
            macroId = id
            deleteDialog.unchecked = unchecked
            title = "Delete \"" + Macros.fields(id).name + "\"?"
            open()
        }

        onAccepted: Macros.remove(macroId)

        contentItem: VCallout {
            tone: "danger"
            icon: "alert-triangle"
            objectName: "macroDeleteText"
            text: deleteDialog.unchecked
                  ? "Visualis couldn't check whether a key or a MIDI cue runs it. If one does, the row stays in Settings > Mappings and does nothing."
                  : "A key or a MIDI cue runs it. The row stays in Settings > Mappings and does nothing."
        }
    }

    delegate: StageRow {
        id: row
        required property string macroId
        required property string name
        required property var steps
        // Names what the library no longer has, such as a deleted prop. The other steps still run.
        readonly property string whyNot: CommandItems.revision >= 0 ? CommandItems.firstBrokenStep(macroId) : ""
        // Shows what the last click did, for a short time.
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

        StageRowText {
            title: row.name
            noteName: "macroNote" + row.index
            note: row.steps.map(s => s.title).join(", ")
            warning: row.whyNot
        }
        VBadge {
            objectName: "macroResult" + row.index
            visible: row.result !== ""
            text: row.result
            tone: "next"
        }
    }
}
