pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The props that are up (#376), in the list's order with the first at the bottom. Nothing here follows the
// slide, so a slide going live never touches them. They go up and come off with a cut.
Item {
    id: root

    property real outputAspect: width / height

    Repeater {
        model: LiveState.props
        delegate: PropView {
            required live   // the model's role
            anchors.fill: parent
            outputAspect: root.outputAspect
        }
    }
}
