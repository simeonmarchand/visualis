pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Inline two-row ProPresenter-style Arrangements drawer for Show mode (#189):
// - Row 1 (Controls + Master Groups): arrangement dropdown, + New (inline naming), Rename,
//   Set Default, Reset to Master, Delete, plus colored Master Group chips (click to append or
//   drag into Order).
// - Row 2 (Arrangement Sequence): draggable colored chips to reorder steps smoothly, or x to remove.
Rectangle {
    id: bar
    objectName: "arrangementBar"

    property string songId: ""
    property string serviceId: ""
    property string itemId: ""
    property string itemArrangementId: ""
    property bool hasCustomSequence: false
    property bool open: false

    // Fires only on explicit dismissal (Save / Cancel / Return / Esc), never on passive focus loss.
    signal focusRestored()

    readonly property bool dragging: dragState.source !== ""
    // Where a drop would land now: a slot in the sequence, or -1 when the pointer isn't over it.
    readonly property int dropSlot: dragState.dropSlot
    readonly property string activeArrangementName: editor.activeArrangementName

    visible: open
    color: Theme.bgSurface
    implicitHeight: open ? (contentCol.implicitHeight + Theme.sm * 2 + 1) : 0
    clip: false

    ArrangementEditor {
        id: editor
        songId: bar.songId
        serviceId: bar.serviceId
        itemId: bar.itemId
        itemArrangementId: bar.itemArrangementId
        hasCustomSequence: bar.hasCustomSequence
        // Only load and listen while open AND actually visible (avoids reloads on hidden SlideGrid).
        active: bar.open && bar.visible
        onChanged: {
            // If an external song/service update arrives mid-drag, cancel cleanly so the ghost
            // chip can never get stranded after Repeater delegates are recreated.
            if (bar.dragging)
                bar.cancelDrag()
        }
    }

    // Loaded on first use, because each song in the whole-service grid has a bar.
    Loader {
        id: deleteDialog
        active: false
        sourceComponent: ArrangementDeleteDialog {
            objectName: "arrangementDeleteDialog"
            undoNote: "This can't be undone."
            onAccepted: {
                if (bar.songId === songId)
                    editor.deleteArrangement(arrangementId)
            }
        }
    }

    Loader {
        id: orderDialog
        active: false
        sourceComponent: AirEditDialog {
            objectName: "arrangementOrderDialog"
            undoNote: "This can't be undone."
        }
    }

    // The labels of the order's blank steps, each listed once. A new arrangement can't hold these steps (#596).
    readonly property var blankStepLabels: editor.sequence.filter(step => step.isBlank).map(step => step.label)
                                                 .filter((label, i, all) => all.indexOf(label) === i)

    function stepGroupIds(): var {
        return editor.sequence.map(step => step.groupId)
    }

    // Edits the order. Asks first if the edit takes the live slide off the screen (#580, #595).
    // `groupIds` are the groups that the edit leaves in the order. `removed` is the group that loses a step, or "".
    function changeOrder(asked: string, acceptText: string, groupIds: var, removed: string, edit: var) {
        orderDialog.active = true
        const question = orderDialog.item as AirEditDialog
        const order = () => [editor.activeArrangementId, ...stepGroupIds()].join()
        const before = order()
        const changesAir = air => {
            if (editor.sequence.length === 0 && groupIds.length === 0)
                return false   // still no steps, so the old slide stays up
            // Also for a named arrangement: one that lost all its steps leaves the old slide up until the next edit.
            if (air.changingItemOrder(bar.itemId, groupIds))
                return true
            return !editor.activeIsCustom && removed !== ""
                   && air.removingStep(bar.songId, editor.activeArrangementId, removed, editor.sequence, editor.arrangements)
        }
        // The question closes if the order changes while it's open, because the edit is for the old order.
        question.run(asked, acceptText, air => order() === before && changesAir(air), edit)
    }

    function insertStep(groupId: string, label: string, slot: int) {
        changeOrder("Add \"" + label + "\" to the order?", "Add", [...stepGroupIds(), groupId], "",
                    () => editor.insertStep(groupId, slot))
    }

    function moveStep(from: int, to: int, label: string) {
        changeOrder("Move \"" + label + "\" in the order?", "Move", stepGroupIds(), "", () => editor.moveStep(from, to))
    }

    function removeStep(index: int, groupId: string, label: string) {
        changeOrder("Remove \"" + label + "\" from the order?", "Remove", editor.groupIdsAfterRemove(index), groupId,
                    () => editor.removeStep(index))
    }

    function resetOrder() {
        changeOrder("Reset the order to all groups?", "Reset", editor.groups.map(group => group.id), "",
                    () => editor.resetToMasterOrder())
    }

    // The new arrangement copies the order without its blank steps.
    function createArrangement(name: string) {
        changeOrder(name === "" ? "Create a new arrangement?" : "Create the arrangement \"" + name + "\"?", "Create",
                    editor.newArrangementGroupIds(), "",
                    () => editor.createArrangement(name))
    }

    Loader {
        id: defaultDialog
        active: false
        sourceComponent: ArrangementDefaultDialog {
            objectName: "arrangementDefaultDialog"
        }
    }

    // These ask first if the live slide's group isn't in the arrangement (#591).
    function makeDefault(arrangement: var) {
        defaultDialog.active = true
        const question = defaultDialog.item as ArrangementDefaultDialog
        question.makeDefault(editor, arrangement)
    }

    function pickArrangement(arrangement: var) {
        if (!editor.inService) {
            makeDefault(arrangement)
            return
        }
        defaultDialog.active = true
        const question = defaultDialog.item as ArrangementDefaultDialog
        question.switchItem(editor, arrangement)
    }

    // The whole-service grid can reuse this row for another item while a question is open, so it closes.
    function closeQuestions() {
        for (const loader of [deleteDialog, orderDialog, defaultDialog])
            (loader.item as ConfirmDialog)?.close()
    }

    // Inline create / rename state ("" | "create" | "rename").
    property string nameMode: ""

    // Owned by `bar` so delegate destruction stops it cleanly (zero dangling callbacks).
    Timer {
        id: focusCancelTimer
        interval: 0
        repeat: false
        onTriggered: {
            if (!nameInput.activeFocus && bar.nameMode !== ""
                && !saveNameBtn.down && !cancelNameBtn.down) {
                bar.nameMode = ""
            }
        }
    }

    function beginCreate() {
        focusCancelTimer.stop()
        nameMode = "create"
        nameInput.text = ""
        nameInput.forceActiveFocus()
    }

    function beginRename() {
        if (!editor.activeIsNamed)
            return
        focusCancelTimer.stop()
        nameMode = "rename"
        nameInput.text = editor.activeArrangementName
        nameInput.selectAll()
        nameInput.forceActiveFocus()
    }

    function cancelNameEdit(restoreFocus: bool) {
        focusCancelTimer.stop()
        if (nameMode === "")
            return
        nameMode = ""
        nameInput.focus = false
        if (restoreFocus)
            bar.focusRestored()
    }

    function commitNameEdit() {
        focusCancelTimer.stop()
        const mode = nameMode
        const text = nameInput.text.trim()
        if (mode === "")
            return
        if (mode === "rename" && text !== "")
            editor.renameArrangement(editor.activeArrangementId, text)
        nameMode = ""
        nameInput.focus = false
        bar.focusRestored()
        // This runs last because it can open a question, which takes the focus.
        if (mode === "create")
            createArrangement(text)
    }

    function deleteActive() {
        deleteDialog.active = true
        const question = deleteDialog.item as ArrangementDeleteDialog
        question.ask(bar.songId, editor.activeArrangementId, editor.activeArrangementName, editor.activeIsDefault)
    }

    // The right-click menus (#571). Like the dialogs, they load on first use.
    function loadedMenu(loader: Loader): VMenu {
        loader.active = true
        return loader.item as VMenu
    }
    // What an open menu is about. The menu closes when this changes, such as when the whole-service grid reuses the
    // row for another item or an import changes the order. Its items would then act on something else.
    readonly property string menuSubject: [itemId, songId, editor.activeArrangementId, ...editor.groups.map(g => g.id),
                                           "order", ...stepGroupIds()].join()
    onMenuSubjectChanged: closeMenus()
    function closeMenus() {
        for (const loader of [barMenu, groupMenu, stepMenu])
            (loader.item as VMenu)?.dismiss()
    }
    // Starts the key of each right-click target, because the whole-service grid has a bar for each song.
    readonly property string menuKey: "arrangement:" + (bar.itemId !== "" ? bar.itemId : bar.songId)

    Loader {
        id: barMenu
        active: false
        sourceComponent: VMenu {
            objectName: "arrangementBarMenu"
            VMenuItem {
                objectName: "newArrangementItem"
                text: "New Arrangement…"
                onTriggered: bar.beginCreate()
            }
            VMenuItem {
                objectName: "renameArrangementItem"
                text: "Rename…"
                offered: editor.activeIsNamed
                onTriggered: bar.beginRename()
            }
            VMenuItem {
                objectName: "defaultArrangementItem"
                text: "Set Default"
                offered: editor.activeIsNamed
                enabled: !editor.activeIsDefault
                onTriggered: bar.makeDefault(editor.arrangements[bar.activeComboIndex])
            }
            VMenuItem {
                objectName: "resetOrderItem"
                text: "Reset Order"
                offered: editor.activeIsNamed
                onTriggered: bar.resetOrder()
            }
            VMenuSeparator {}
            VMenuItem {
                objectName: "deleteArrangementItem"
                text: "Delete…"
                offered: editor.activeIsNamed
                onTriggered: bar.deleteActive()
            }
        }
    }

    Loader {
        id: groupMenu
        active: false
        sourceComponent: GroupMenu { objectName: "arrangementGroupMenu" }
    }

    component GroupMenu: VMenu {
        id: groupActions
        property var group: ({})   // as in editor.groups
        VMenuItem {
            objectName: "appendGroupItem"
            text: "Add to the End"
            onTriggered: bar.insertStep(groupActions.group.id, groupActions.group.label, -1)
        }
    }

    Loader {
        id: stepMenu
        active: false
        sourceComponent: StepMenu { objectName: "arrangementStepMenu" }
    }

    component StepMenu: VMenu {
        id: steps
        property int index: -1
        property var step: ({})   // as in editor.sequence
        VMenuItem {
            objectName: "moveStepLeft"
            text: "Move Left"
            enabled: steps.index > 0
            onTriggered: bar.moveStep(steps.index, steps.index - 1, steps.step.label)
        }
        VMenuItem {
            objectName: "moveStepRight"
            text: "Move Right"
            enabled: steps.index < editor.sequence.length - 1
            onTriggered: bar.moveStep(steps.index, steps.index + 1, steps.step.label)
        }
        VMenuSeparator {}
        VMenuItem {
            objectName: "removeStepItem"
            text: "Remove"
            onTriggered: bar.removeStep(steps.index, steps.step.groupId, steps.step.label)
        }
    }

    function resetTransientState() {
        closeQuestions()
        closeMenus()
        cancelDrag()
        focusCancelTimer.stop()
        if (nameMode !== "") {
            nameMode = ""
            nameInput.focus = false
        }
    }

    onOpenChanged: if (!open) resetTransientState()
    onSongIdChanged: resetTransientState()
    onItemIdChanged: resetTransientState()

    // Cohesive drag-and-drop state shared across Master palette chips and Sequence chips.
    QtObject {
        id: dragState
        property string source: ""     // "" | "master" | "sequence"
        property string groupId: ""
        property int fromIndex: -1
        property string label: ""
        property color color: Theme.groupNone
        property real x: 0
        property real y: 0
        property int dropSlot: -1
        property real indicatorX: 0
        property real indicatorY: 0
        property bool overZone: false
    }

    function cancelDrag() {
        dragState.source = ""
        dragState.groupId = ""
        dragState.fromIndex = -1
        dragState.dropSlot = -1
        dragState.overZone = false
    }

    function updateDropTarget(barPoint: point) {
        dragState.x = barPoint.x
        dragState.y = barPoint.y
        const seqPt = bar.mapToItem(sequenceZone, barPoint.x, barPoint.y)
        // Generous vertical margin around the sequence zone so dragging feels forgiving.
        const inside = seqPt.x >= -16 && seqPt.x <= sequenceZone.width + 16
                    && seqPt.y >= -20 && seqPt.y <= sequenceZone.height + 24
        dragState.overZone = inside
        if (!inside) {
            dragState.dropSlot = -1
            return
        }
        const flowPt = bar.mapToItem(sequenceFlow, barPoint.x, barPoint.y)
        const count = sequenceRepeater.count
        if (count === 0) {
            dragState.dropSlot = 0
            dragState.indicatorX = 0
            dragState.indicatorY = 0
            return
        }

        // Group chips into visual rows (by y) so multi-line wrapped Flows target accurately.
        const rows = []
        for (let i = 0; i < count; ++i) {
            const item = sequenceRepeater.itemAt(i)
            if (!item)
                continue
            let row = null
            for (let r = 0; r < rows.length; ++r) {
                if (Math.abs(rows[r].y - item.y) <= 4) {
                    row = rows[r]
                    break
                }
            }
            if (!row) {
                row = { y: item.y, height: item.height, items: [] }
                rows.push(row)
            }
            row.items.push({ index: i, item: item })
        }
        if (rows.length === 0) {
            dragState.dropSlot = 0
            dragState.indicatorX = 0
            dragState.indicatorY = 0
            return
        }

        // Pick the visual row closest vertically to the pointer.
        let bestRow = rows[0]
        let bestDist = Math.abs(flowPt.y - (bestRow.y + bestRow.height / 2))
        for (let r = 1; r < rows.length; ++r) {
            const d = Math.abs(flowPt.y - (rows[r].y + rows[r].height / 2))
            if (d < bestDist) {
                bestDist = d
                bestRow = rows[r]
            }
        }

        // Within that row, find the insertion boundary left-to-right.
        for (let k = 0; k < bestRow.items.length; ++k) {
            const entry = bestRow.items[k]
            const midX = entry.item.x + entry.item.width / 2
            if (flowPt.x < midX) {
                dragState.dropSlot = entry.index
                dragState.indicatorX = Math.max(0, entry.item.x - 4)
                dragState.indicatorY = entry.item.y
                return
            }
        }
        const last = bestRow.items[bestRow.items.length - 1]
        dragState.dropSlot = last.index + 1
        dragState.indicatorX = last.item.x + last.item.width + 2
        dragState.indicatorY = last.item.y
    }

    function finishDrag() {
        const src = dragState.source
        const gid = dragState.groupId
        const from = dragState.fromIndex
        const label = dragState.label
        const slot = bar.dropSlot
        cancelDrag()
        if (slot < 0)
            return
        if (src === "master") {
            bar.insertStep(gid, label, slot)
        } else if (src === "sequence") {
            if (slot === from || slot === from + 1)
                return
            const target = slot > from ? slot - 1 : slot
            bar.moveStep(from, target, label)
        }
    }

    // Shared drag-or-click MouseArea for both Master palette and Sequence chips.
    component ChipDragArea: MouseArea {
        id: area
        required property string sourceKind
        required property string groupId
        required property int fromIndex
        required property string chipLabel
        required property color chipAccent
        property bool clickAppends: false

        hoverEnabled: true
        preventStealing: true
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor

        property point pressPos
        property bool didDrag: false

        onPressed: mouse => {
            pressPos = area.mapToItem(bar, mouse.x, mouse.y)
            didDrag = false
        }
        onPositionChanged: mouse => {
            if (!pressed)
                return
            const pt = area.mapToItem(bar, mouse.x, mouse.y)
            if (!didDrag && Math.abs(pt.x - pressPos.x) < 5 && Math.abs(pt.y - pressPos.y) < 5)
                return
            if (!didDrag) {
                didDrag = true
                dragState.source = area.sourceKind
                dragState.groupId = area.groupId
                dragState.fromIndex = area.fromIndex
                dragState.label = area.chipLabel
                dragState.color = area.chipAccent
            }
            bar.updateDropTarget(pt)
        }
        onReleased: {
            if (didDrag) {
                didDrag = false
                bar.finishDrag()
            } else if (area.clickAppends) {
                bar.insertStep(area.groupId, area.chipLabel, -1)
            }
        }
        onCanceled: {
            didDrag = false
            bar.cancelDrag()
        }
    }

    // Dropdown display model synced to ArrangementEditor.
    readonly property var comboLabels: {
        const out = []
        for (let i = 0; i < editor.arrangements.length; ++i) {
            const a = editor.arrangements[i]
            out.push(a.isDefault && !a.isMaster ? (a.name + " (Default)") : a.name)
        }
        return out
    }
    readonly property int activeComboIndex: {
        const id = editor.activeArrangementId
        for (let i = 0; i < editor.arrangements.length; ++i) {
            if (editor.arrangements[i].id === id)
                return i
        }
        return editor.arrangements.length > 0 ? 0 : -1
    }

    // Under the controls. They take only the left button, so a right-click on one is for the bar.
    MenuTarget {
        anchors.fill: parent
        key: bar.menuKey
        menuFor: () => bar.nameMode === "" && editor.loaded ? bar.loadedMenu(barMenu) : null
        markRadius: 0
    }

    ColumnLayout {
        id: contentCol
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.sm
        anchors.leftMargin: Theme.md
        anchors.rightMargin: Theme.md
        spacing: Theme.sm

        // Row 1: Controls + Master Groups palette (compact wrapping Flow).
        Flow {
            id: topRowFlow
            Layout.fillWidth: true
            spacing: 6

            Row {
                height: 26
                spacing: Theme.xs + 2

                VComboBox {
                    id: arrangementCombo
                    objectName: "arrangementCombo"
                    visible: bar.nameMode === ""
                    width: Math.min(220, Math.max(145, implicitContentWidth + 36))
                    implicitHeight: 26
                    focusPolicy: Qt.NoFocus
                    model: bar.comboLabels
                    onActivated: idx => {
                        if (idx >= 0 && idx < editor.arrangements.length)
                            bar.pickArrangement(editor.arrangements[idx])
                        // Re-sync in case nothing changed, because a question is open or the library was busy.
                        arrangementCombo.currentIndex = bar.activeComboIndex
                    }

                    Binding {
                        target: arrangementCombo
                        property: "currentIndex"
                        value: bar.activeComboIndex
                    }
                }

                // Inline name input for "+ New" and "Rename".
                TextField {
                    id: nameInput
                    objectName: "arrangementNameInput"
                    visible: bar.nameMode !== ""
                    width: 175
                    height: 26
                    font: Theme.fontBody
                    color: Theme.textPrimary
                    placeholderText: bar.nameMode === "create" ? "Arrangement name…" : "Rename arrangement…"
                    placeholderTextColor: Theme.textTertiary
                    selectByMouse: true
                    leftPadding: Theme.sm
                    rightPadding: Theme.sm
                    topPadding: 0
                    bottomPadding: 0
                    verticalAlignment: TextInput.AlignVCenter
                    background: Rectangle {
                        radius: Theme.radiusSm
                        color: Theme.bgWindow
                        border.width: 1
                        border.color: nameInput.activeFocus ? Theme.accent : Theme.borderDefault
                    }
                    onAccepted: bar.commitNameEdit()
                    Keys.onEscapePressed: bar.cancelNameEdit(true)
                    onActiveFocusChanged: {
                        // Passive focus loss (Esc shortcut or clicking elsewhere) closes inline
                        // entry on the next tick without stealing focus back from the new target.
                        if (!activeFocus && bar.nameMode !== "")
                            focusCancelTimer.restart()
                    }
                }

                VButton {
                    id: saveNameBtn
                    objectName: "saveArrangementNameButton"
                    visible: bar.nameMode !== ""
                    text: "Save"
                    variant: "primary"
                    compact: true
                    height: 26
                    focusPolicy: Qt.NoFocus
                    onClicked: bar.commitNameEdit()
                }

                VButton {
                    id: cancelNameBtn
                    objectName: "cancelArrangementNameButton"
                    visible: bar.nameMode !== ""
                    text: "Cancel"
                    variant: "ghost"
                    compact: true
                    height: 26
                    focusPolicy: Qt.NoFocus
                    onClicked: bar.cancelNameEdit(true)
                }

                Text {
                    objectName: "blankStepsNote"
                    visible: bar.nameMode === "create" && bar.blankStepLabels.length > 0
                    width: Math.min(implicitWidth, 320)
                    height: 26
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    text: "Blank steps (" + bar.blankStepLabels.join(", ") + ") aren't copied."
                    font: Theme.fontCaption
                    color: Theme.textSecondary
                }

                VButton {
                    objectName: "newArrangementButton"
                    visible: bar.nameMode === ""
                    text: "New"
                    iconName: "plus"
                    variant: "secondary"
                    compact: true
                    height: 26
                    focusPolicy: Qt.NoFocus
                    onClicked: bar.beginCreate()
                }

                VIconButton {
                    objectName: "renameArrangementButton"
                    visible: bar.nameMode === "" && editor.activeIsNamed
                    width: 26
                    height: 26
                    iconSize: 13
                    iconName: "edit"
                    tooltipText: "Rename arrangement"
                    focusPolicy: Qt.NoFocus
                    onClicked: bar.beginRename()
                }

                VButton {
                    objectName: "defaultArrangementButton"
                    visible: bar.nameMode === "" && editor.activeIsNamed && !editor.activeIsDefault
                    text: "Set Default"
                    variant: "ghost"
                    compact: true
                    height: 26
                    focusPolicy: Qt.NoFocus
                    onClicked: bar.makeDefault(editor.arrangements[bar.activeComboIndex])
                }

                VIconButton {
                    objectName: "resetArrangementButton"
                    visible: bar.nameMode === "" && editor.activeIsNamed
                    width: 26
                    height: 26
                    iconSize: 13
                    iconName: "rotate-ccw"
                    tooltipText: "Reset to all groups in order"
                    focusPolicy: Qt.NoFocus
                    onClicked: bar.resetOrder()
                }

                VIconButton {
                    objectName: "deleteArrangementButton"
                    visible: bar.nameMode === "" && editor.activeIsNamed
                    width: 26
                    height: 26
                    iconSize: 13
                    iconName: "trash"
                    tooltipText: "Delete arrangement"
                    focusPolicy: Qt.NoFocus
                    onClicked: bar.deleteActive()
                }
            }

            // Hairline separator between Controls and Master Groups palette.
            Item {
                width: 9
                height: 26
                visible: editor.groups.length > 0

                Rectangle {
                    anchors.centerIn: parent
                    width: 1
                    height: 16
                    color: Theme.borderDefault
                }
            }

            Text {
                visible: editor.groups.length > 0
                height: 26
                verticalAlignment: Text.AlignVCenter
                text: "GROUPS"
                font: Theme.fontSection
                color: Theme.textTertiary
            }

            Repeater {
                model: editor.groups
                delegate: Rectangle {
                    id: masterChip
                    required property var modelData
                    required property int index
                    objectName: "masterGroupChip_" + index

                    readonly property color accentCol: Theme.groupFill(modelData.color ?? "")
                    readonly property bool hovered: masterArea.containsMouse

                    height: 26
                    width: masterChipRow.implicitWidth + 14
                    radius: Theme.radiusSm
                    color: hovered ? Qt.rgba(accentCol.r, accentCol.g, accentCol.b, 0.32)
                                   : Qt.rgba(accentCol.r, accentCol.g, accentCol.b, 0.18)
                    border.width: 1
                    border.color: hovered ? Qt.rgba(accentCol.r, accentCol.g, accentCol.b, 0.85)
                                          : Qt.rgba(accentCol.r, accentCol.g, accentCol.b, 0.45)

                    Row {
                        id: masterChipRow
                        anchors.centerIn: parent
                        spacing: 5

                        Rectangle {
                            width: 6
                            height: 6
                            radius: 3
                            color: masterChip.accentCol
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        Text {
                            text: masterChip.modelData.label ?? ""
                            font: Theme.fontCaption
                            color: Theme.textPrimary
                            anchors.verticalCenter: parent.verticalCenter
                        }

                        VIcon {
                            name: "plus"
                            size: 10
                            color: Theme.textSecondary
                            opacity: masterChip.hovered ? 1.0 : 0.55
                            anchors.verticalCenter: parent.verticalCenter
                        }
                    }

                    ChipDragArea {
                        id: masterArea
                        anchors.fill: parent
                        sourceKind: "master"
                        groupId: masterChip.modelData.id ?? ""
                        fromIndex: -1
                        chipLabel: masterChip.modelData.label ?? ""
                        chipAccent: masterChip.accentCol
                        clickAppends: true
                    }
                    MenuTarget {
                        anchors.fill: parent
                        key: bar.menuKey + ":group:" + masterChip.modelData.id
                        menuFor: () => {
                            const menu = bar.loadedMenu(groupMenu) as GroupMenu
                            menu.group = masterChip.modelData
                            return menu
                        }
                    }
                }
            }
        }

        // Row 2: Active Arrangement Sequence (draggable colored pills + drop indicator).
        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.sm

            Column {
                Layout.preferredWidth: 52
                Layout.alignment: Qt.AlignTop
                Layout.topMargin: 5
                spacing: 1

                Text {
                    text: "ORDER"
                    font: Theme.fontSection
                    color: Theme.textTertiary
                }
                Text {
                    text: editor.sequence.length === 1 ? "1 step" : editor.sequence.length + " steps"
                    font: Theme.fontMonoCaption
                    color: Theme.textTertiary
                }
            }

            Rectangle {
                id: sequenceZone
                objectName: "arrangementSequenceZone"
                Layout.fillWidth: true
                implicitHeight: Math.max(36, sequenceFlow.implicitHeight + 12)
                radius: Theme.radiusSm
                color: Theme.bgWindow
                border.width: 1
                border.color: dragState.overZone ? Theme.accent : Theme.borderSubtle

                Text {
                    visible: editor.sequence.length === 0
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.sm
                    text: "Drop sections here or click a group above to build this arrangement"
                    font: Theme.fontCaption
                    color: Theme.textTertiary
                }

                Flow {
                    id: sequenceFlow
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 6
                    spacing: 6

                    Repeater {
                        id: sequenceRepeater
                        model: editor.sequence
                        delegate: Rectangle {
                            id: stepChip
                            required property var modelData
                            required property int index
                            objectName: "sequenceStepChip_" + index

                            // True if the song has no group for this step, such as a Planning Center "Intro".
                            // The chip then has an outline, with no fill or color bar.
                            readonly property bool isBlank: modelData.isBlank
                            readonly property color accentCol: Theme.groupFill(modelData.color ?? "")
                            readonly property bool isBeingDragged: dragState.source === "sequence" && dragState.fromIndex === index
                            readonly property bool hovered: stepArea.containsMouse || removeArea.containsMouse

                            height: 24
                            width: stepChipRow.implicitWidth + 12
                            radius: Theme.radiusSm
                            opacity: isBeingDragged ? 0.30 : 1.0
                            color: isBlank ? "transparent"
                                 : hovered ? Qt.rgba(accentCol.r, accentCol.g, accentCol.b, 0.38)
                                           : Qt.rgba(accentCol.r, accentCol.g, accentCol.b, 0.25)
                            border.width: 1
                            border.color: hovered ? accentCol
                                                  : Qt.rgba(accentCol.r, accentCol.g, accentCol.b, 0.60)

                            ToolTip.visible: isBlank && stepArea.containsMouse && !bar.dragging
                            ToolTip.delay: 600
                            ToolTip.text: "A blank slide. The song has no group for it."

                            // Left color bar matching SlideTile's group badge.
                            Rectangle {
                                visible: !stepChip.isBlank
                                anchors.left: parent.left
                                anchors.top: parent.top
                                anchors.bottom: parent.bottom
                                anchors.margins: 1
                                width: 3
                                radius: 2
                                color: stepChip.accentCol
                            }

                            ChipDragArea {
                                id: stepArea
                                anchors.fill: parent
                                anchors.rightMargin: 18
                                sourceKind: "sequence"
                                groupId: stepChip.modelData.groupId ?? ""
                                fromIndex: stepChip.index
                                chipLabel: stepChip.modelData.label ?? ""
                                chipAccent: stepChip.accentCol
                            }

                            Row {
                                id: stepChipRow
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 8
                                spacing: 5

                                Text {
                                    text: stepChip.modelData.label ?? ""
                                    font: Theme.fontCaption
                                    color: stepChip.isBlank ? Theme.textSecondary : Theme.textPrimary
                                    anchors.verticalCenter: parent.verticalCenter
                                }

                                Rectangle {
                                    objectName: "removeStepButton_" + stepChip.index
                                    width: 15
                                    height: 15
                                    radius: Theme.radiusPill
                                    anchors.verticalCenter: parent.verticalCenter
                                    color: removeArea.containsMouse ? Qt.rgba(1, 1, 1, 0.18) : "transparent"

                                    VIcon {
                                        anchors.centerIn: parent
                                        name: "x"
                                        size: 9
                                        color: removeArea.containsMouse ? Theme.textPrimary : Theme.textSecondary
                                    }

                                    MouseArea {
                                        id: removeArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        preventStealing: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: bar.removeStep(stepChip.index, stepChip.modelData.groupId, stepChip.modelData.label)
                                    }
                                }
                            }

                            MenuTarget {
                                anchors.fill: parent
                                key: bar.menuKey + ":step:" + stepChip.index + ":" + stepChip.modelData.groupId
                                menuFor: () => {
                                    const menu = bar.loadedMenu(stepMenu) as StepMenu
                                    menu.index = stepChip.index
                                    menu.step = stepChip.modelData
                                    return menu
                                }
                            }
                        }
                    }
                }

                // Crisp vertical insertion indicator line inside sequenceFlow while dragging.
                Rectangle {
                    id: dropIndicator
                    objectName: "arrangementDropIndicator"
                    visible: bar.dropSlot >= 0
                    x: sequenceFlow.x + dragState.indicatorX
                    y: sequenceFlow.y + dragState.indicatorY - 1
                    width: 2
                    height: 26
                    radius: 1
                    color: Theme.accent
                    z: 20

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.top: parent.top
                        anchors.topMargin: -2
                        width: 6
                        height: 6
                        radius: 3
                        color: Theme.accent
                    }
                }
            }
        }

        // Inline error line (e.g. busy SQLite lock or song limit exceeded).
        Text {
            objectName: "arrangementErrorText"
            visible: editor.error !== ""
            Layout.fillWidth: true
            text: editor.error
            font: Theme.fontCaption
            color: Theme.warning
            wrapMode: Text.Wrap   // a long group name can be in it
        }
    }

    // Floating ghost pill following cursor during drag.
    Rectangle {
        id: dragGhost
        objectName: "arrangementDragGhost"
        visible: bar.dragging
        x: dragState.x - width / 2
        y: dragState.y - height / 2
        width: ghostText.implicitWidth + 22
        height: 24
        radius: Theme.radiusSm
        color: Qt.rgba(dragState.color.r, dragState.color.g, dragState.color.b, 0.85)
        border.width: 1.5
        border.color: Theme.textOnAccent
        opacity: 0.92
        z: 100

        Text {
            id: ghostText
            objectName: "arrangementDragGhostLabel"
            anchors.centerIn: parent
            text: dragState.label
            font: Theme.fontCaption
            color: Theme.groupLabelTextOn(dragState.color)
        }
    }

    // Bottom hairline separating the drawer from the slide grid below.
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: Theme.borderSubtle
    }
}
