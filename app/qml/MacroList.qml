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
        const services = Macros.usedBy(id)
        if (mapped === false && services?.length === 0)
            Macros.remove(id)
        else
            deleteDialog.ask(id, mapped, services)
    }

    function addMacro() {
        macroDialog.openFor("")
    }

    readonly property MacroDialog dialog: MacroDialog { id: macroDialog }

    readonly property DeleteConfirm confirm: DeleteConfirm {
        id: deleteDialog
        objectName: "macroDeleteDialog"
        property string macroId: ""
        property var mapped: false   // InputMappings.runs, undefined when the mappings couldn't be read
        property var services: []    // Macros.usedBy, undefined when the services couldn't be read

        duringService: true

        function ask(id: string, mapped: var, services: var) {
            macroId = id
            deleteDialog.mapped = mapped
            deleteDialog.services = services
            title = "Delete \"" + Macros.fields(id).name + "\"?"
            open()
        }

        onAccepted: Macros.remove(macroId)

        contentItem: VCallout {
            tone: "danger"
            icon: "alert-triangle"
            objectName: "macroDeleteText"
            text: [mappedText, servicesText].filter(part => part !== "").join("\n\n")

            readonly property string mappedText: deleteDialog.mapped === undefined
                ? "Visualis couldn't check whether a key or a MIDI cue runs it. If one does, the row stays in Settings > Mappings and does nothing."
                : deleteDialog.mapped ? "A key or a MIDI cue runs it. The row stays in Settings > Mappings and does nothing."
                : ""
            readonly property string servicesText: deleteDialog.services === undefined
                ? "Visualis couldn't check whether a slide in a service runs it. If one does, the slide still goes live and runs nothing."
                : deleteDialog.services.length > 0
                ? "Slides in " + deleteDialog.services.join(", ") + " run it. They still go live, but run nothing."
                : ""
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
