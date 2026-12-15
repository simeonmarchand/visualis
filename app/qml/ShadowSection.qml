pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Visualis.Ui

// A shadow's controls in a style panel, which expand under the section header. The Text tab uses it
// for the text's shadow and the Box tab for the box's shadow (#400). Each path is `prefix`, a dot,
// and the shadow's key, for example "shadow.blur" or "boxShadow.blur". Object names start with
// `prefix`, for example "boxShadowEnabledCheck".
ColumnLayout {
    id: section

    required property string prefix
    property string title: "Shadow"
    property string colorTooltip: "Shadow color"
    // The shadow as the style map has it: {enabled, color, opacity, blur, offset}.
    property var value: ({})
    property var overridden: []
    property var mixed: []
    property bool expanded: false
    property bool editable: true
    property int labelWidth: 64
    property int refHeight: 1080

    signal toggled()
    signal edited(string path, var value)
    signal resetRequested(string path)
    // The panel opens its color dialog and sends `edited(path, color)`.
    signal colorRequested(string path, color current)

    function path(key: string): string {
        return section.prefix + "." + key
    }

    Layout.fillWidth: true
    spacing: Theme.sm

    CollapsibleHeader {
        objectName: section.prefix + "SectionHeader"
        title: section.title
        expanded: section.expanded
        hasOverride: section.overridden.some(p => p.startsWith(section.prefix + "."))
        onToggled: section.toggled()
    }

    ColumnLayout {
        enabled: section.editable
        Layout.fillWidth: true
        Layout.leftMargin: Theme.xs
        visible: section.expanded
        spacing: Theme.xs

        VInspectorRow {
            Layout.fillWidth: true
            label: "Enabled"
            labelWidth: section.labelWidth
            overridden: section.overridden.includes(section.path("enabled"))
            mixed: section.mixed.includes(section.path("enabled"))
            resetObjectName: "reset_" + section.path("enabled")
            onResetRequested: section.resetRequested(section.path("enabled"))

            VCheckBox {
                objectName: section.prefix + "EnabledCheck"
                checked: section.value?.enabled ?? false
                onClicked: section.edited(section.path("enabled"), checked)
            }
            Item { Layout.fillWidth: true }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Color"
            labelWidth: section.labelWidth
            overridden: section.overridden.includes(section.path("color"))
            mixed: section.mixed.includes(section.path("color"))
            resetObjectName: "reset_" + section.path("color")
            onResetRequested: section.resetRequested(section.path("color"))

            VColorSwatch {
                objectName: section.prefix + "ColorSwatch"
                color: section.value?.color ?? "#000000"
                tooltipText: section.colorTooltip
                onClicked: section.colorRequested(section.path("color"), color)
            }
            Label {
                Layout.fillWidth: true
                text: String(section.value?.color ?? "#000000").toUpperCase()
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Opacity"
            labelWidth: section.labelWidth
            overridden: section.overridden.includes(section.path("opacity"))
            mixed: section.mixed.includes(section.path("opacity"))
            resetObjectName: "reset_" + section.path("opacity")
            onResetRequested: section.resetRequested(section.path("opacity"))

            VSlider {
                Layout.fillWidth: true
                from: 0
                to: 1
                value: section.value?.opacity ?? 1
                onMoved: section.edited(section.path("opacity"), Math.round(value * 100) / 100)
            }
            Label {
                text: Math.round((section.value?.opacity ?? 1) * 100) + "%"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 44
            }
        }

        VInspectorRow {
            Layout.fillWidth: true
            label: "Blur"
            labelWidth: section.labelWidth
            overridden: section.overridden.includes(section.path("blur"))
            mixed: section.mixed.includes(section.path("blur"))
            resetObjectName: "reset_" + section.path("blur")
            onResetRequested: section.resetRequested(section.path("blur"))

            VSlider {
                Layout.fillWidth: true
                from: 0
                to: 1
                value: section.value?.blur ?? 0
                onMoved: section.edited(section.path("blur"), Math.round(value * 100) / 100)
            }
            Label {
                text: Math.round((section.value?.blur ?? 0) * 100) + "%"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 44
            }
        }

        // The offset in reference pixels, from -2% to 2% of the output's height. Positive values point down and right.
        VInspectorRow {
            Layout.fillWidth: true
            label: "Offset"
            labelWidth: section.labelWidth
            overridden: section.overridden.includes(section.path("offset"))
            mixed: section.mixed.includes(section.path("offset"))
            resetObjectName: "reset_" + section.path("offset")
            onResetRequested: section.resetRequested(section.path("offset"))

            VSlider {
                Layout.fillWidth: true
                from: -0.02
                to: 0.02
                value: section.value?.offset ?? 0
                onMoved: section.edited(section.path("offset"), Math.round(value * 10000) / 10000)
            }
            Label {
                text: Math.round((section.value?.offset ?? 0) * section.refHeight) + " px"
                font: Theme.fontMonoCaption
                color: Theme.textSecondary
                Layout.preferredWidth: 44
            }
        }
    }
}
