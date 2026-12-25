pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// Adds a prop (#376), or edits the one whose id openFor() gets, with a preview of it on a 16:9 output.
// Nothing here reaches the audience's screen until Save. If a save fails, the dialog stays open and says why.
VDialog {
    id: dialog
    objectName: "propDialog"
    title: propId === "" ? "New Prop" : "Edit Prop"
    iconName: "image"
    preferredWidth: 640

    property string propId: ""
    // The fields the controls below hold themselves. The name and the words are in their text fields.
    property bool picture: false
    property string color: "#FFFFFF"
    property bool bold: false
    property bool fill: false
    property string media: ""
    property int place: 8
    property real size: 0

    readonly property var fields: ({
        name: nameField.text, picture: picture, text: textArea.text, color: color, bold: bold, fill: fill,
        media: media, place: place, size: size
    })
    readonly property var sizes: Props.sizes(picture)
    readonly property bool complete: nameField.text.trim() !== ""
                                     && (picture ? media !== "" : textArea.text.trim() !== "")
    readonly property var placeNames: ["Top left", "Top", "Top right", "Left", "Center", "Right",
                                       "Bottom left", "Bottom", "Bottom right"]

    function openFor(id: string) {
        const saved = Props.fields(id)
        propId = id
        picture = saved.picture ?? false
        color = saved.color ?? "#FFFFFF"
        bold = saved.bold ?? false
        fill = saved.fill ?? false
        media = saved.media ?? ""
        place = saved.place ?? 8
        size = saved.size ?? sizes.usual
        nameField.text = saved.name ?? ""
        textArea.text = saved.text ?? ""
        Props.clearReport()
        open()
        nameField.selectAll()
        nameField.forceActiveFocus()
    }

    // A picture's size is a share of the width and the words' of the height, so it starts over.
    function setPicture(on: bool) {
        if (on === picture)
            return
        picture = on
        size = sizes.usual
    }

    function save() {
        if (propId === "" ? Props.add(fields) : Props.edit(propId, fields))
            accept()
    }

    onRejected: Props.clearReport()

    component FieldLabel: Label {
        Layout.preferredWidth: 48
        color: Theme.textSecondary
        font: Theme.fontCaption
    }

    BackgroundPicker {
        id: picturePicker
        objectName: "propPicturePicker"
        title: "Choose Picture"
        imagesOnly: true
    }

    VColorDialog {
        id: colorDialog
        onAccepted: dialog.color = selectedColor.toString().toUpperCase()
    }

    contentItem: ColumnLayout {
        spacing: Theme.md

        VCallout {
            objectName: "propProblem"
            Layout.fillWidth: true
            visible: text !== ""
            icon: "alert-triangle"
            text: Props.report
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.lg

            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: Theme.sm + 2

                RowLayout {
                    spacing: Theme.sm
                    FieldLabel { text: "Name" }
                    TextField {
                        id: nameField
                        objectName: "propName"
                        Layout.fillWidth: true
                        implicitHeight: 34
                        font: Theme.fontBody
                        color: Theme.textPrimary
                        placeholderText: "Giving"
                        placeholderTextColor: Theme.textTertiary
                        selectionColor: Theme.accentMuted
                        selectedTextColor: Theme.textPrimary
                        selectByMouse: true
                        maximumLength: Props.maxNameLength
                        leftPadding: Theme.md - 2
                        rightPadding: Theme.md - 2
                        Accessible.name: "Name"
                        onAccepted: if (dialog.complete) dialog.save()
                        background: Rectangle {
                            radius: Theme.radiusSm
                            color: Theme.bgPanel
                            border.width: nameField.activeFocus ? 1.5 : 1
                            border.color: nameField.activeFocus ? Theme.accent
                                        : nameField.hovered ? Theme.borderStrong : Theme.borderDefault
                        }
                    }
                }

                RowLayout {
                    spacing: Theme.sm
                    FieldLabel { text: "Shows" }
                    VSegmentedControl {
                        objectName: "propKind"
                        Layout.fillWidth: true
                        compact: true
                        model: ["Text", "Picture"]
                        currentIndex: dialog.picture ? 1 : 0
                        onActivated: index => dialog.setPicture(index === 1)
                    }
                }

                ScrollView {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 84
                    visible: !dialog.picture
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
                    ScrollBar.vertical: VScrollBar {}

                    TextArea {
                        id: textArea
                        objectName: "propText"
                        font: Theme.fontBody
                        color: Theme.textPrimary
                        placeholderText: "Text GIVE to 12345"
                        placeholderTextColor: Theme.textTertiary
                        selectionColor: Theme.accentMuted
                        selectedTextColor: Theme.textPrimary
                        selectByMouse: true
                        wrapMode: TextArea.Wrap
                        textFormat: TextEdit.PlainText
                        KeyNavigation.priority: KeyNavigation.BeforeItem
                        KeyNavigation.tab: boldBox
                        Accessible.name: "Text"
                        background: Rectangle {
                            radius: Theme.radiusSm
                            color: Theme.bgPanel
                            border.width: textArea.activeFocus ? 1.5 : 1
                            border.color: textArea.activeFocus ? Theme.accent : Theme.borderDefault
                        }
                    }
                }

                RowLayout {
                    visible: !dialog.picture
                    spacing: Theme.md
                    VColorSwatch {
                        objectName: "propColor"
                        color: dialog.color
                        tooltipText: "Text color"
                        onClicked: {
                            colorDialog.selectedColor = dialog.color
                            colorDialog.open()
                        }
                    }
                    VCheckBox {
                        id: boldBox
                        objectName: "propBold"
                        text: "Bold"
                        checked: dialog.bold
                        onToggled: dialog.bold = checked
                    }
                    VCheckBox {
                        objectName: "propFill"
                        text: "Box behind the text"
                        checked: dialog.fill
                        onToggled: dialog.fill = checked
                    }
                }

                RowLayout {
                    visible: dialog.picture
                    spacing: Theme.sm
                    FieldLabel { text: "Picture" }
                    Label {
                        objectName: "propPictureName"
                        // Reading assets makes this re-evaluate when the media library changes.
                        readonly property string assetName: MediaLibrary.assets && MediaLibrary.asset(dialog.media).name || ""
                        Layout.fillWidth: true
                        text: assetName !== "" ? assetName : dialog.media === "" ? "None" : "No longer in the media library"
                        textFormat: Text.PlainText
                        font: Theme.fontBody
                        color: assetName !== "" ? Theme.textPrimary : dialog.media === "" ? Theme.textTertiary : Theme.warning
                        elide: Text.ElideMiddle
                    }
                    VButton {
                        objectName: "propChoosePicture"
                        text: "Choose…"
                        variant: "secondary"
                        onClicked: picturePicker.pick(dialog.media, id => dialog.media = id)
                    }
                }

                RowLayout {
                    spacing: Theme.sm
                    FieldLabel { text: "Size" }
                    VSlider {
                        objectName: "propSize"
                        Layout.fillWidth: true
                        from: dialog.sizes.smallest
                        to: dialog.sizes.largest
                        value: dialog.size
                        Accessible.name: "Size"
                        onMoved: dialog.size = value
                    }
                    Label {
                        Layout.preferredWidth: 38
                        text: (dialog.size * 100).toFixed(dialog.size < 0.1 ? 1 : 0) + "%"
                        font: Theme.fontMonoCaption
                        color: Theme.textSecondary
                        horizontalAlignment: Text.AlignRight
                    }
                }
            }

            ColumnLayout {
                Layout.alignment: Qt.AlignTop
                spacing: Theme.md

                // A checkerboard, so a transparent picture and white or black words all show.
                Rectangle {
                    Layout.preferredWidth: 288
                    Layout.preferredHeight: 162
                    color: "#5A5A5E"
                    clip: true

                    Grid {
                        columns: 16
                        Repeater {
                            model: 144
                            Rectangle {
                                required property int index
                                width: 18
                                height: 18
                                color: (index + Math.floor(index / 16)) % 2 === 0 ? "transparent" : "#6E6E73"
                            }
                        }
                    }
                    PropView {
                        objectName: "propPreview"
                        anchors.fill: parent
                        live: Props.draft(dialog.fields)
                    }
                }

                Grid {
                    Layout.alignment: Qt.AlignHCenter
                    columns: 3
                    spacing: 3
                    Repeater {
                        model: dialog.placeNames
                        AbstractButton {
                            id: cell
                            required property int index
                            required property string modelData
                            objectName: "propPlace" + index
                            implicitWidth: 40
                            implicitHeight: 24
                            checkable: true
                            checked: dialog.place === index
                            hoverEnabled: true
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData
                            onClicked: {
                                dialog.place = index
                                checked = Qt.binding(() => dialog.place === index)
                            }
                            background: Rectangle {
                                radius: Theme.radiusSm
                                color: cell.checked ? Theme.accent : cell.hovered ? Theme.bgSurfaceHover : Theme.bgPanel
                                border.width: cell.visualFocus ? 2 : 1
                                border.color: cell.visualFocus ? Theme.textPrimary : Theme.borderDefault
                            }
                            VTooltip {
                                visible: cell.hovered
                                text: cell.modelData
                            }
                        }
                    }
                }
            }
        }
    }

    footer: VDialogFooter {
        VButton {
            text: "Cancel"
            variant: "secondary"
            onClicked: dialog.reject()
        }

        Item { Layout.fillWidth: true }

        VButton {
            objectName: "propSave"
            text: "Save"
            variant: "primary"
            enabled: dialog.complete
            onClicked: dialog.save()
        }
    }
}
