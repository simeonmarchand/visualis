pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes

// Crisp monochrome vector icon rendered via QtQuick.Shapes CurveRenderer (spec §4).
// Uses zero MultiEffect passes so it is safe inside ListView and GridView delegates.
Item {
    id: root

    property string name: ""
    property real size: 16
    property color color: Theme.textSecondary
    property real strokeWidth: 1.65
    property bool filled: false

    readonly property string pathData: Icons.pathFor(name)

    implicitWidth: size
    implicitHeight: size

    Shape {
        id: shape
        width: 24
        height: 24
        anchors.centerIn: parent
        scale: root.size / 24
        preferredRendererType: Shape.CurveRenderer
        visible: root.pathData !== ""

        ShapePath {
            strokeColor: root.color
            strokeWidth: root.strokeWidth
            fillColor: root.filled ? root.color : "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin

            PathSvg {
                path: root.pathData
            }
        }
    }
}
