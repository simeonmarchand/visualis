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
    onDeleteRequested: id => deleteDialog.ask(id)

    function addMacro() {
        macroDialog.openFor("")
    }

    readonly property MacroDialog dialog: MacroDialog { id: macroDialog }

    readonly property DeleteConfirm confirm: DeleteConfirm {
        id: deleteDialog
        objectName: "macroDeleteDialog"
        property string macroId: ""
        property var users: []           // what runs the macro, as far as it could check
        property bool unchecked: false   // the services or the mappings couldn't be read

        duringService: true

        // Asks only if something runs the macro, or if it couldn't check.
        function ask(id: string) {
            const services = Macros.usedBy(id)
            const mapped = InputMappings.runs("run_macro", id)
            macroId = id
            users = (services ?? []).concat(mapped ? ["a key or a MIDI cue"] : [])
            unchecked = services === undefined || mapped === undefined
            if (users.length === 0 && !unchecked) {
                Macros.remove(id)
                return
            }
            title = "Delete \"" + Macros.fields(id).name + "\"?"
            open()
        }

        onAccepted: Macros.remove(macroId)

        contentItem: UsageCallout {
            objectName: "macroDeleteText"
            users: deleteDialog.users
            unchecked: deleteDialog.unchecked
            consequence: "Slides still go live, and nothing runs in its place."
            unusedText: ""
        }
    }

    delegate: StageRow {
        id: row
        required property string macroId
        required property string name
        required property var steps
        // Names what the library no longer has, such as a deleted prop. The other steps still run.
        readonly property string whyNot: CommandItems.revision >= 0 ? CommandItems.firstBrokenStep(macroId) : ""
        // Shows what the last run did, for a short time.
        property string result: ""

        function showResult(did: bool) {
            result = did ? "Ran" : "Nothing to do"
            resultShown.restart()
        }

        list: root
        itemId: macroId
        Accessible.name: "Run " + name
        onClicked: {
            if (secondClick.running)   // a double click runs it once
                return
            secondClick.start()
            showResult(Commands.run("run_macro", macroId))
        }

        // A slide that runs the macro as it goes live (#604) shows it here too.
        Connections {
            target: LiveState
            function onSlideMacroRan(macroId: string, did: bool) {
                if (macroId === row.macroId)
                    row.showResult(did)
            }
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
