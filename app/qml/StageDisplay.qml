import QtQuick
import Visualis.Ui

// What the people on stage see (plan 5.5): the stage template chosen for the stage output
// (#140), drawn from LiveState: high-contrast text, and any slide images the template asks for.
FittedStageView {
    regions: StageLayout.regions
    backgroundColor: StageLayout.backgroundColor
    layoutAspect: StageLayout.layoutAspect
}
