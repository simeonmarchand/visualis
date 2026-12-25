#pragma once

#include "library/churchlogo.h"
#include "library/grouplibrary.h"
#include "library/medialibrary.h"
#include "library/songlibrary.h"
#include "live/commandsqml.h"
#include "live/livestate.h"
#include "live/macros.h"
#include "live/props.h"
#include "live/stagemessages.h"
#include "live/stagetimers.h"
#include "output/stagelayout.h"

#include <QFont>
#include <QPointer>
#include <QQmlEngine>
#include <QtQml/qqmlregistration.h>

// Verify RegionStyle::fontCapitalization() matches QFont::Capitalization without linking QtGui in core/.
static_assert(int(QFont::MixedCase) == 0);
static_assert(int(QFont::AllUppercase) == 1);
static_assert(int(QFont::Capitalize) == 4);

// Makes core's LiveState the `LiveState` singleton in QML: the one state the operator
// window changes and every output renders (plan 5.2). Backgrounds are checked against the
// media library (#98).
struct LiveStateForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::LiveState)
    QML_NAMED_ELEMENT(LiveState)
    QML_SINGLETON

public:
    static visualis::LiveState *create(QQmlEngine *qml, QJSEngine *)
    {
        auto *live = new visualis::LiveState;
        QPointer<MediaLibrary> media = qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary");
        live->setMediaCheck([media](const QUuid &id) {
            return visualis::checkMedia(media ? media->snapshot() : visualis::MediaSnapshot{}, id);
        });
        // So the Logo button warns about a missing logo file before anyone presses it (#360).
        if (media)
            QObject::connect(media, &MediaLibrary::snapshotChanged, live, &visualis::LiveState::recheckLogo);
        // The church's group list sets the group hot keys (#429).
        GroupLibrary *groups = qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary")->groupLibrary();
        live->setGroupList(groups->groups());
        QObject::connect(groups, &GroupLibrary::groupsChanged, live, [live, groups] { live->setGroupList(groups->groups()); });
        // The church logo that go to logo shows (#360).
        ChurchLogo *logo = qml->singletonInstance<ChurchLogo *>("Visualis.Ui", "ChurchLogo");
        live->setLogo(QUuid::fromString(logo->assetId()));
        QObject::connect(logo, &ChurchLogo::assetIdChanged, live,
                         [live, logo] { live->setLogo(QUuid::fromString(logo->assetId())); });
        // The saved stage messages (#373). show_stage_message picks from them.
        StageMessages *messages = qml->singletonInstance<StageMessages *>("Visualis.Ui", "StageMessages");
        live->stageMessage()->setSaved(messages->messages());
        QObject::connect(messages, &StageMessages::listChanged, live,
                         [live, messages] { live->stageMessage()->setSaved(messages->messages()); });
        QObject::connect(messages, &StageMessages::messageEdited, live->stageMessage(),
                         &visualis::StageMessageState::applyEdit);
        // The saved stage timers (#372). start_stage_timer picks from them.
        StageTimers *timers = qml->singletonInstance<StageTimers *>("Visualis.Ui", "StageTimers");
        live->stageTimer()->setSaved(timers->timers());
        QObject::connect(timers, &StageTimers::listChanged, live,
                         [live, timers] { live->stageTimer()->setSaved(timers->timers()); });
        QObject::connect(timers, &StageTimers::timerEdited, live->stageTimer(), &visualis::StageTimerState::applyEdit);
        // The saved macros (#428). run_macro picks from them.
        Macros *macros = qml->singletonInstance<Macros *>("Visualis.Ui", "Macros");
        live->setMacros(macros->macros());
        QObject::connect(macros, &Macros::listChanged, live, [live, macros] { live->setMacros(macros->macros()); });
        // Logs a macro that a slide ran (#604). The call is queued, because the signal can come before the outputs
        // get the slide. It looks up Commands when it runs, so the live state doesn't create Commands early.
        QObject::connect(live, &visualis::LiveState::slideMacroRan, live,
                         [qml = QPointer(qml)](const QString &macroId, bool did, const QList<visualis::StepRun> &steps) {
                             auto *commands = qml ? qml->singletonInstance<Commands *>("Visualis.Ui", "Commands") : nullptr;
                             if (commands)
                                 commands->logSlideMacro(macroId, did, steps);
                         }, Qt::QueuedConnection);
        // Runs set_stage_layout (#428). It finds the layout when it runs, so the live state doesn't create it early.
        live->setChooseStageLayout([qml = QPointer(qml)](const QUuid &id) {
            auto *layout = qml ? qml->singletonInstance<StageLayout *>("Visualis.Ui", "StageLayout") : nullptr;
            return layout && layout->switchTo(id);
        });
        // The saved props (#376). toggle_prop picks from them.
        Props *props = qml->singletonInstance<Props *>("Visualis.Ui", "Props");
        live->props()->setSaved(props->props());
        QObject::connect(props, &Props::listChanged, live, [live, props] { live->props()->setSaved(props->props()); });
        QObject::connect(props, &Props::propEdited, live->props(), &visualis::PropState::applyEdit);
        QObject::connect(props, &Props::propRemoved, live->props(), &visualis::PropState::takeOff);
        if (media) {
            QObject::connect(media, &MediaLibrary::snapshotChanged, live->props(), &visualis::PropState::recheckPictures);
            media->addInUse([up = QPointer(live->props())](const QUuid &asset) {
                return up ? visualis::whyPropsUse(*up, asset) : QString();
            });
        }
        return live;
    }
};

// The type of LiveState.stageMessage (#373), so QML can bind to its text.
struct StageMessageStateForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::StageMessageState)
    QML_ANONYMOUS
};

// The types of LiveState.props and its rows' `live` (#376), so QML can bind to them.
struct PropStateForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::PropState)
    QML_ANONYMOUS
};

struct LivePropForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::LiveProp)
    QML_VALUE_TYPE(liveProp)
};

// The types of LiveState.stageTimer and its `live` (#372), so QML can call live.text(now).
struct StageTimerStateForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::StageTimerState)
    QML_ANONYMOUS
};

struct LiveStageTimerForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::LiveStageTimer)
    QML_VALUE_TYPE(stageTimer)
};

// The type of LiveState.itemTiming (#562), so QML can call itemTiming.text(now).
struct LiveItemTimingForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::LiveItemTiming)
    QML_VALUE_TYPE(itemTiming)
};

// The content layer's value types (#93), so outputs and previews can bind to
// LiveState.content.regions.main.style.fontFamily and declare typed properties.
struct SlideContentForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::Content)
    QML_VALUE_TYPE(slideContent)
};

struct ContentRegionForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::ContentRegion)
    QML_VALUE_TYPE(contentRegion)
};

struct RegionStyleForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::RegionStyle)
    QML_VALUE_TYPE(regionStyle)
};

// A stage clock box's format (#394), so StageRegions can call clockFormat.format(now).
struct ClockFormatForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::ClockFormat)
    QML_VALUE_TYPE(clockFormat)
};

struct TextShadowForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::Shadow)
    QML_VALUE_TYPE(textShadow)
};

struct TextOutlineForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::Outline)
    QML_VALUE_TYPE(textOutline)
};

struct BoxFillForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::BoxFill)
    QML_VALUE_TYPE(boxFill)
};

struct ScrollStyleForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::Scroll)
    QML_VALUE_TYPE(scrollStyle)
};

struct BoxStrokeForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::BoxStroke)
    QML_VALUE_TYPE(boxStroke)
};

struct LayerTransitionForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::Transition)
    QML_VALUE_TYPE(layerTransition)
};

// What layerTransition.mix(progress, covers) returns (#414).
struct TransitionMixForeign
{
    Q_GADGET
    QML_FOREIGN(visualis::TransitionMix)
    QML_VALUE_TYPE(transitionMix)
};
