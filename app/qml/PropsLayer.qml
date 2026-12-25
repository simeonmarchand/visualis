pragma ComponentBehavior: Bound
import QtQuick
import Visualis.Ui

// The props that are up (#376), in the list's order with the first at the bottom. The audience output and
// the right rail's live picture both draw this, above the lower third and below the cover. Nothing here
// depends on the slide, so a slide going live never changes the props. They appear and disappear with a cut.
// When no props are up, nothing is created.
Loader {
    id: root

    property bool shown: true
    property real outputAspect: width / height

    active: shown && LiveState.props.count > 0
    sourceComponent: Item {
        objectName: "propsLayer"

        Repeater {
            model: LiveState.props
            delegate: PropView {
                required live   // the model's role
                anchors.fill: parent
                outputAspect: root.outputAspect
            }
        }
    }
}
