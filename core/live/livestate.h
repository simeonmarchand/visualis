#pragma once

#include "live/itemtiming.h"
#include "live/liveitem.h"
#include "live/macro.h"
#include "live/propstate.h"
#include "live/stagemessagestate.h"
#include "live/stagetimerstate.h"
#include "media/mediaresolve.h"
#include "media/mediasequence.h"
#include "service/slideadvance.h"
#include "song/grouplist.h"

#include <QObject>
#include <QUrl>

#include <functional>
#include <optional>
#include <utility>

namespace visualis {

// What is live right now: the one state every output renders (plan 5.2). The operator
// window changes it through the commands below; audience and stage windows only read it,
// so a reopened output window re-renders from here and loses nothing.
//
// Every change emits changed(), except that the operator's transitions, the stage message and the
// stage timer have their own signals. Outputs redraw the whole state instead of tracking deltas.
// It takes finished LiveItems (liveitem.h) and never sees templates (#93).
class LiveState : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool hasSlide READ hasSlide NOTIFY changed)
    Q_PROPERTY(bool hasContent READ hasContent NOTIFY changed)
    Q_PROPERTY(QString songTitle READ songTitle NOTIFY changed)
    // The live song's id without braces, empty when nothing is live; lets a view tell
    // whether the song it shows is the live one.
    Q_PROPERTY(QString songId READ songId NOTIFY changed)
    Q_PROPERTY(int slideIndex READ slideIndex NOTIFY changed)
    // "<group id>/<index in group>", the song slide's key in its song (as songslide's slideKey), or
    // "" when no song slide is showing.
    Q_PROPERTY(QString slideKey READ slideKey NOTIFY changed)
    Q_PROPERTY(int slideCount READ slideCount NOTIFY changed)
    Q_PROPERTY(QString currentText READ currentText NOTIFY changed)
    Q_PROPERTY(QString nextText READ nextText NOTIFY changed)
    Q_PROPERTY(QString currentNotes READ currentNotes NOTIFY changed)
    Q_PROPERTY(QString groupLabel READ groupLabel NOTIFY changed)
    Q_PROPERTY(QString groupColor READ groupColor NOTIFY changed)
    // What the stage shows when there is no slide for Next to go to (#639).
    Q_PROPERTY(QString endText READ endText NOTIFY changed)
    // The notes and group of the slide next() goes to (#391).
    Q_PROPERTY(QString nextSlideNotes READ nextSlideNotes NOTIFY changed)
    Q_PROPERTY(QString nextSlideGroupLabel READ nextSlideGroupLabel NOTIFY changed)
    Q_PROPERTY(QString nextSlideGroupColor READ nextSlideGroupColor NOTIFY changed)
    // The group after the current one in the arrangement, like ProPresenter's "Next in
    // Arrangement" (#391).
    Q_PROPERTY(QString nextArrangementGroupLabel READ nextArrangementGroupLabel NOTIFY changed)
    Q_PROPERTY(QString nextArrangementGroupColor READ nextArrangementGroupColor NOTIFY changed)
    // What the stage's next slide image draws (#392). It is the text layer and background that Next
    // would show. The background is an asset id or a color.
    Q_PROPERTY(visualis::Content nextContent READ nextContent NOTIFY changed)
    Q_PROPERTY(QString nextBackgroundId READ nextBackgroundId NOTIFY changed)
    Q_PROPERTY(QString nextBackgroundColor READ nextBackgroundColor NOTIFY changed)
    Q_PROPERTY(bool textCleared READ textCleared NOTIFY changed)
    Q_PROPERTY(bool backgroundCleared READ backgroundCleared NOTIFY changed)
    Q_PROPERTY(bool lowerThirdCleared READ lowerThirdCleared NOTIFY changed)
    Q_PROPERTY(bool hasLowerThird READ hasLowerThird NOTIFY changed)
    // How long the live service item has run (#562). Only the stage shows it.
    Q_PROPERTY(visualis::LiveItemTiming itemTiming READ itemTiming NOTIFY changed)
    // Whether the background layer's video is paused on its frame (#361). A media tile reads it for
    // its Playing mark.
    Q_PROPERTY(bool backgroundPaused READ backgroundPaused NOTIFY changed)
    // The background layer's asset id without braces, or its color "#RRGGBB" (#399). Empty for
    // none.
    Q_PROPERTY(QString backgroundId READ backgroundId NOTIFY changed)
    // Why the last background asked for isn't showing (its file is missing or won't decode),
    // for the operator; empty once a background shows.
    Q_PROPERTY(QString backgroundAlert READ backgroundAlert NOTIFY changed)
    // The live service and, when what's live came from it, the item (#51). Ids without
    // braces, empty when none; itemIndex is -1 when the live item isn't in the service.
    Q_PROPERTY(QString serviceId READ serviceIdString NOTIFY changed)
    Q_PROPERTY(QString itemId READ itemIdString NOTIFY changed)
    Q_PROPERTY(int itemIndex READ itemIndex NOTIFY changed)
    // The service the live item came from (#156): unlike serviceId, opening another service
    // doesn't change it while that item is on screen. Empty for a library song or nothing.
    Q_PROPERTY(QString liveServiceId READ liveServiceIdString NOTIFY changed)
    // Says where the live slide came from. LiveState.Nowhere means that nothing is live. LiveState.Service is a
    // service's item, LiveState.Library is a library song, and LiveState.Passage is a looked-up passage (#416).
    Q_PROPERTY(Origin origin READ origin NOTIFY changed)
    // Where next() goes: the service item (-1 when Next stays in a live item that isn't in
    // the service, or goes nowhere) and its slide (-1 when it goes nowhere).
    Q_PROPERTY(int nextItemIndex READ nextItemIndex NOTIFY changed)
    Q_PROPERTY(int nextSlideIndex READ nextSlideIndex NOTIFY changed)
    // The id of the item nextItemIndex names, without braces; empty when it's -1.
    Q_PROPERTY(QString nextItemId READ nextItemIdString NOTIFY changed)
    // The text layer on screen, even while cleared; empty with no slide. A slide that carries
    // no content (a media or lower-third item) leaves the one before it up.
    Q_PROPERTY(visualis::Content content READ content NOTIFY changed)
    // The lower-third layer on screen (#385), independent of content and background. A slide
    // carrying no lower third leaves it alone until replaced or cleared.
    Q_PROPERTY(visualis::Content lowerThird READ lowerThird NOTIFY changed)
    // Why what's live is an older copy, empty when it isn't (see update()); for the operator.
    Q_PROPERTY(QString heldBack READ heldBack NOTIFY changed)
    // What covers the audience output (#360): LiveState.None, LiveState.Black or LiveState.Logo.
    Q_PROPERTY(Cover cover READ cover NOTIFY changed)
    // The church logo's asset id without braces, which setLogo sets. It is empty for none. Then
    // the file the logo cover shows, and why the logo can't show, for the operator.
    Q_PROPERTY(QString logoId READ logoId NOTIFY changed)
    Q_PROPERTY(QUrl logoSource READ logoSource NOTIFY changed)
    Q_PROPERTY(QString logoAlert READ logoAlert NOTIFY changed)
    // The operator's transitions (#414), keyed "content" and "background" as in a template's
    // transitions. Each is {kind, ms, text}. Kind and text are "" while the layer follows its
    // slides, and ms is the length the transition will have once set.
    Q_PROPERTY(QVariantMap operatorTransitions READ operatorTransitionsMap NOTIFY operatorTransitionsChanged)
    Q_PROPERTY(int maxTransitionMs READ maxTransitionMs CONSTANT)
    // The stage message (#373), which has its own changed().
    Q_PROPERTY(visualis::StageMessageState *stageMessage READ stageMessage CONSTANT)
    // The stage timer (#372), which has its own changed().
    Q_PROPERTY(visualis::StageTimerState *stageTimer READ stageTimer CONSTANT)
    // The props that are up (#376), which have their own changed().
    Q_PROPERTY(visualis::PropState *props READ props CONSTANT)

public:
    enum class Cover { None, Black, Logo };
    Q_ENUM(Cover)
    enum class Origin { Nowhere, Service, Library, Passage };
    Q_ENUM(Origin)
    enum class Layer { Content, Background };

    explicit LiveState(QObject *parent = nullptr);

    // Takes the item live at the given slide (liveSong() for a song from the library). Shows
    // the text again if it was cleared. Returns false, with no slide showing, when the index
    // is out of range or the item has no slides; the item is still live so the operator can
    // pick another slide. An item that isn't in the service, such as a library song or a
    // looked-up passage (#416), stops Next at its last slide and names no service. An item with
    // an error, such as a song over the size limits in songlimits.h, isn't taken live at all.
    // What's live stays, refused() says why, and the call returns false.
    bool show(const LiveItem &item, int index = 0);

    // Puts back a state saved earlier (crash recovery, #25): the item at that slide with its
    // clears, and the service it came from, if any. An index that no longer fits leaves the
    // item live with no slide, as show() does. setService() with the same service afterwards
    // picks the service back up at that item. An item with an error is refused as in show(),
    // leaving everything as it was; returns false then.
    // The background comes back through the media check, as setBackground(): one whose file
    // is missing leaves the layer as it was, and says so in backgroundAlert().
    // `heldContent` puts back the text layer held under a slide that carries none (a media
    // item, #128); a slide with its own content replaces it, and no slide clears it.
    // `service` is the one being run; `liveService` the one the item came from, when another
    // has been opened since (null: `service`).
    // `cover` puts back black or the logo (#360), so a hidden slide stays hidden. A Logo cover
    // with no logo set comes back black. `fromNoService` is the value fromNoService() reported.
    // It is true when the item came from no service, as a looked-up passage does (#416).
    bool restore(const LiveItem &item, int index, bool textCleared, const BackgroundLayer &background = {},
                 const QUuid &service = {}, const std::optional<Content> &heldContent = std::nullopt,
                 const QUuid &liveService = {}, Cover cover = Cover::None, bool fromNoService = false,
                 const std::optional<Content> &heldLowerThird = std::nullopt, bool lowerThirdCleared = false);

    // Swaps in a new rendering of the live item (after its song or template changed), keeping
    // the slide index, clamped to the slides it has now. The live item is the one with the
    // same service item id, or, for a library song, the same song id. Returns false, changing
    // nothing, when `item` isn't the live one. A rendering that can't show (its song deleted,
    // or over the limits) never blanks the output: the copy on screen stays, and heldBack()
    // says why until another item goes live.
    bool update(const LiveItem &item);

    // The service being run, one LiveItem per service item in order (#51). Doesn't change
    // which item is showing: when the live item is among `items` the service carries on from
    // it (after a reorder, an edit, or a recovery) with its new rendering, as update() does;
    // otherwise Next and Previous stay in what's live until an item is taken live. Call again
    // after every change to the service, its songs, or their templates.
    // `defaultBackground` fills an empty background layer on the next slide move that carries
    // none, never on this call: an operator's "None" stays until a slide changes.
    void setService(const QUuid &id, const QList<LiveItem> &items, const BackgroundRef &defaultBackground = {});
    void clearService() { setService({}, {}); }
    // The service being run, reloaded from storage, where another program may have changed
    // it (#176). Next and Previous follow `items` from now on, but unlike setService() what's
    // on screen stays exactly as it was, even when the live item changed or is gone, until
    // an item is taken live or Next or Previous steps into another one.
    void reloadService(const QUuid &id, const QList<LiveItem> &items, const BackgroundRef &defaultBackground);
    const QList<LiveItem> &serviceItems() const { return m_items; }

    // Takes item n of the service live at slide `slide` (-1: its last slide). False, with
    // nothing changed, when there's no such item or slide; headers have no slides.
    bool goToItem(int n, int slide = 0);
    // Switches to `id` and takes item `n` live at `slide` (-1: its last slide) in one
    // transition (#163). False, with nothing changed, when there's no such item or slide.
    bool goToServiceItem(const QUuid &id, const QList<LiveItem> &items, const BackgroundRef &defaultBackground,
                         int n, int slide = 0);

    // Step through the slides, crossing groups. In a service, Next at an item's last slide
    // goes to the first slide of the next item that has slides, and Previous at an item's
    // first slide to the last slide of the one before; with nothing live, Next starts the
    // service. At either end nothing changes and they return false. A step shows the text
    // again if it was cleared.
    Q_INVOKABLE bool next();
    Q_INVOKABLE bool previous();
    // The layers that clearing hides, each with whether it applies.
    struct Layers {
        bool text = false;
        bool background = false;
        bool lowerThird = false;
        bool operator==(const Layers &) const = default;
    };
    Layers clearedLayers() const { return {m_textCleared, m_background.cleared, m_lowerThirdCleared}; }
    // The step a slide timer takes from the current slide (#377). Stay means there is no step. That is so
    // with no slide showing, and on the last slide in three cases: `then` is Stay, `then` is NextItem but
    // Next has no other item to go to, or `then` is StartOver but the item has one slide. Taking that same
    // slide live again would repeat its transition.
    struct AutoStep {
        enum class Kind { Stay, NextSlide, StartOver, NextItem };
        Kind kind = Kind::Stay;
        Layers reveals;   // the cleared layers that the step would show again
    };
    AutoStep autoStep(SlideAdvance::Then then) const;
    // Takes that step, and returns false for Stay. It takes the slide live as Next does, but leaves an empty
    // background empty. The operator may have picked None, and the service's default must not undo that by
    // itself.
    bool takeAutoStep(SlideAdvance::Then then);
    // Whether an automatic step is being taken. It is true for the whole of takeAutoStep(), including the
    // slide's macro, so every slide the step takes live leaves an empty background empty. It is still true while
    // changed() and slideWentLive() are sent, so a view that follows the live slide asks in its handler, and
    // leaves the operator's place alone. Not a property, because a binding would keep the old answer.
    Q_INVOKABLE bool inAutoStep() const { return m_inAutoStep; }
    // Also brings back cleared text when n is the current slide.
    Q_INVOKABLE bool goToSlide(int n);
    // Jumps to the start of the next group whose hot key, from GroupMatcher::hotKey, is
    // `letter`, ignoring case. The search starts after the current slide and wraps to the
    // beginning. Pressing the key again steps from Verse 1 to Verse 2, and "go to Chorus" works
    // when the Chorus isn't next in the arrangement. A label in another language takes its
    // entry's key, so "Spanish - Chorus" is C. Before #429 it was S. Returns false when no
    // group in the arrangement has that key.
    Q_INVOKABLE bool goToGroupWithHotKey(const QString &letter);
    // Takes the song slide live, for a slide's hot key (#532). If the live item is that song, the
    // search starts after its current slide and wraps round the item, so a second press steps to
    // the next repeat of the group. Next it searches the service's items after the live one,
    // wrapping to the start. Returns false and changes nothing when neither has the slide, so a
    // song that isn't in the service being run never goes live.
    bool goToSongSlide(const SongSlideRef &slide);
    // The church's group list (#429), which gives each group its hot key. It is the built-in
    // list until set.
    void setGroupList(const GroupList &groups) { m_groups = GroupMatcher(groups); }

    // Clearing keeps the song and position, so Next carries on from where it was.
    Q_INVOKABLE void clearText();
    Q_INVOKABLE void clearBackground();
    Q_INVOKABLE void clearLowerThird();
    Q_INVOKABLE void clearAll();
    // Brings a cleared background back (plan 5.8 show_background).
    Q_INVOKABLE void showBackground();
    // Clears the background, or shows it again if it's cleared. Always fades, even when the
    // layer's transition is a cut (#361 fade_background). Returns false when there is no background.
    bool fadeBackground();
    // Pauses the background's video, or plays it again (#361 play_pause_background). For a still that
    // moves through its playlist, this stops or starts its time (#574). Any other still shows no
    // change. A new background starts playing. Returns false when there is no background.
    bool toggleBackgroundPaused();
    // Mutes the background's video, or unmutes it (#506 mute_background). Until the operator chooses,
    // a video that loops is muted and one that plays once is heard. A new background starts from its
    // own end action. Returns false, and does nothing, when there is no background or while it isn't
    // on screen yet (see backgroundShowing), so a press during a load never changes the next video's
    // sound.
    bool toggleBackgroundMuted();

    // Covers every layer of the audience output with black (#360, plan 5.8 `black`). The layers
    // keep changing underneath. A second press or any slide taken live uncovers it.
    Q_INVOKABLE bool goToBlack();
    // Covers the audience output with the church logo (plan 5.8 `logo`). The same actions uncover
    // it. Returns false and changes nothing when no logo is set. If the logo's file fails the media
    // check, the cover shows black instead, because the operator wanted the slide off screen, and
    // logoAlert() says why. A second press still uncovers it.
    Q_INVOKABLE bool goToLogo();
    // Covers the audience output with `cover`, or uncovers it with None. show_black, show_logo and uncover
    // call it (#428). Returns false and changes nothing when the output already has that cover, or when no
    // logo is set. A logo whose file fails the media check shows black, as in goToLogo().
    bool setCover(Cover cover);
    // Sets the church logo, a library setting that the app passes in. Changing the logo while it
    // is up shows the new one. Removing it while it is up goes to black, never back to the slide.
    void setLogo(const QUuid &asset);
    // Checks the logo's file again, after the media library's assets changed, so logoSource and
    // logoAlert say what a press would show before the operator presses it.
    void recheckLogo();

    // The operator's transition for a layer (GLOSSARY.md "Operator transition", #414). While set,
    // content() and background() report it in place of the layer's own, so it is the transition of
    // whatever goes on or off that layer next: a new slide or clearing the text, a new background,
    // Clear and Show. The layers keep their own, which come back when it's unset. Setting it emits
    // only operatorTransitionsChanged, so the screen doesn't change. fadeBackground still fades.
    // It isn't saved. The app starts with none, and taking another service live keeps them.
    void setOperatorTransition(Layer layer, const std::optional<Transition> &transition);
    std::optional<Transition> operatorTransition(Layer layer) const;
    // For QML. Changes `layer` ("content" or "background") by `change`, keyed as a template's
    // transitions are and in the form TemplateEditor::setTransition takes. {kind} or {ms} alone
    // changes only that field. Kind "" unsets it. It remembers the kind and length while unset,
    // starting from a template's defaults (Transitions). Returns false and changes nothing for a
    // layer, kind or length it can't take.
    Q_INVOKABLE bool setOperatorTransition(const QString &layer, const QVariantMap &change);
    QVariantMap operatorTransitionsMap() const;
    static int maxTransitionMs();

    // The stage message (#373). It's separate from the layers.
    StageMessageState *stageMessage() const { return m_stageMessage; }
    // The stage timer (#372). It's separate from the layers too.
    StageTimerState *stageTimer() const { return m_stageTimer; }
    // The props over the slides (#376). Of everything here, only clearAll() changes them.
    PropState *props() const { return m_props; }

    // Draws another layout on the stage output, for set_stage_layout (#428). The app keeps the layouts, so the
    // app sets the function that chooses one. That function returns false when there's no such layout, or when
    // the layout is already drawn. If the app hasn't set the function, this returns false.
    bool chooseStageLayout(const QUuid &layout)
    {
        return !layout.isNull() && m_chooseStageLayout && m_chooseStageLayout(layout);
    }
    void setChooseStageLayout(std::function<bool(const QUuid &)> choose) { m_chooseStageLayout = std::move(choose); }

    // The library's saved macros (#428). run_macro picks from them.
    void setMacros(const MacroList &macros) { m_macros = macros; }
    std::optional<Macro> macro(const QUuid &id) const;
    // While a Batch exists, changed() and slideWentLive() wait. When it ends, each is sent at most once. The
    // outputs start a transition at each changed(). Without a Batch, a macro that changes a layer twice would
    // remove the old slide at once and fade the new one in from nothing. The stage message, the stage timer and
    // the props have no transitions, so they still send their own changed() at once. A change to one of them
    // also sends LiveState's changed() at the end.
    class Batch
    {
    public:
        explicit Batch(LiveState &live) : m_live(live) { ++live.m_batches; }
        ~Batch();
        Q_DISABLE_COPY_MOVE(Batch)

    private:
        LiveState &m_live;
    };
    bool inBatch() const { return m_batches > 0; }
    // How many times each layer was cleared and another item went live, counting every step of a macro. A
    // listener gets a signal only at the end of a Batch. It compares two of these to find what the steps did.
    struct History {
        int text = 0;
        int background = 0;
        int lowerThird = 0;
        int item = 0;
    };
    const History &history() const { return m_history; }
    // The history when the last slide went live. A macro can have later steps after that.
    const History &historyAtSlide() const { return m_historyAtSlide; }

    // The service item whose time is running (#562), for the stage only. The time starts when the
    // item goes live. Clears, covers and service changes don't affect it. Taking something live from
    // outside the service doesn't affect it either.
    const LiveItemTiming &itemTiming() const { return m_itemClock.running(); }
    // Copies `item`'s run settings (overrides::takeRunSettings) to the live item. They are its planned length,
    // its slide timer and its slides' macros. Doesn't run the macros, and doesn't change the slides. Does
    // nothing unless `item` is live.
    void updateRunSettings(const ServiceItem &item);
    // Restores the crash journal's timing and counts the time the app was closed. If the timing
    // can't be correct, this returns false and changes nothing.
    bool restoreItemTiming(const LiveItemTiming &timing);
    // Replaces the Mac's clock for the item timing, so tests don't have to wait.
    void setClock(std::function<QDateTime()> now) { m_now = std::move(now); }

    // The background layer (#98). A slide changes only the layers it carries (plan 5.2): one
    // carrying a background sets it as this does on each move; one carrying none leaves it,
    // unless the layer is empty and the service has a default (setService). Setting the
    // background that's already live changes nothing, not even the transition. The exception is a
    // cleared background, which shows again. Another asset is checked first
    // (setMediaCheck): when its file isn't there the layer stays as it was, backgroundAlert()
    // says why, and it returns false. A solid color (#399) has no file and always shows. A null
    // background empties the layer. The layer remembers the media playlist the asset is from
    // (#574). A slide's background has no playlist.
    bool setBackground(const BackgroundRef &background, const Transition &transition, const QUuid &playlist = {});
    // The operator picked `id` from the media library or the picker. `id` is an asset id, a color
    // "#RRGGBB", or empty for none. The background changes with the live item's template's
    // background transition. Any other `id` is refused. It returns false and the layer keeps its
    // background. `playlist` is the id of the media playlist it was picked in. The background then
    // moves through that playlist (#574). `playlist` is empty for a pick from anywhere else.
    Q_INVOKABLE bool pickBackground(const QString &id, const QString &playlist = {});
    // Moves the background to `asset`, the next file in the layer's playlist (#574), with the transition
    // of a pick. A video's sound starts from its own end action. A cleared background stays
    // cleared. Returns false when the file can't be shown, as setBackground() does.
    bool advanceBackground(const QUuid &asset);
    // Picks the next or the previous file in the layer's playlist (#423, next_background and
    // prev_background). Returns false when there is no file to step to. LiveState doesn't know a
    // playlist's files, so the app sets the function that steps, BackgroundSequence::step. Without that
    // function, this returns false.
    bool stepBackground(SequenceStep step) { return m_stepBackground && m_stepBackground(step); }
    void setStepBackground(std::function<bool(SequenceStep)> step) { m_stepBackground = std::move(step); }
    // Pauses the live item's slide timer, or starts it again (#377 play_pause_slides). Returns false when
    // the item has no slide timer or no slide to go to. The app runs the timer, so the app sets the function
    // that does this, SlideTimer::toggle. Without that function, this returns false.
    bool toggleSlideTimer() { return m_toggleSlideTimer && m_toggleSlideTimer(); }
    void setToggleSlideTimer(std::function<bool()> toggle) { m_toggleSlideTimer = std::move(toggle); }
    // The background layer. When the operator's transition (#414) is set, it replaces the layer's
    // own, since the next change uses it.
    BackgroundLayer background() const;
    // The layer with the transition it arrived with, for the crash journal.
    const BackgroundLayer &storedBackground() const { return m_background; }
    // The player couldn't show `asset` after all (its file went, or it won't decode) and is
    // still showing `showing`'s asset: the layer goes back to `showing` (its cleared state and
    // transition from before the pick too), so it says what the outputs show,
    // and backgroundAlert() says why. Asking for `asset` again tries again. Nothing changes
    // when the layer has moved on from `asset` already.
    void backgroundFailed(const QUuid &asset, const BackgroundLayer &showing, const QString &why);
    // Called when the player's video of `asset` plays once to its end and holds its last frame
    // (#495). Pauses the layer, so Play starts the video again. Does nothing when the layer has
    // moved to another background.
    void backgroundEnded(const QUuid &asset);
    // Called by the background player when `asset` is on screen (#506), and whether its video loops,
    // which sets whether it's muted until the operator chooses. A null asset: nothing is on screen.
    void backgroundShowing(const QUuid &asset, bool loops);
    // Puts back a journal's background on its own, checked as setBackground() does: for when
    // the journal's item was refused but its background can still show.
    void restoreBackground(const BackgroundLayer &layer);

    // How assets are checked before they go live: checkMedia over the media library's
    // snapshot in the app. It runs on this thread, so it must be quick (one stat). Without
    // one, every asset is accepted, with no path.
    void setMediaCheck(MediaCheckFn check)
    {
        m_props->setMediaCheck(check);
        m_check = std::move(check);
    }
    MediaCheck checkMedia(const QUuid &asset) const;

    const LiveItem &item() const { return m_live; }   // what's live, whole
    const Song &song() const { return m_live.song; }
    QUuid arrangementId() const { return m_live.arrangement; }   // null for the default
    const QList<LiveSlide> &slides() const { return m_live.slides; }
    const SongSlide *currentSlide() const;   // null when no slide is showing
    // The text layer. When the operator's transition (#414) is set, it replaces the layer's own,
    // since the next change uses it.
    Content content() const;
    // The text layer when the current slide carries none (a media or lower-third item) and it
    // isn't empty; nullopt when the current slide owns the text layer or no slide is showing (#128).
    std::optional<Content> heldContent() const;
    // The lower-third layer (#385), even while cleared; empty until a lower-third slide goes live.
    Content lowerThird() const { return m_lowerThird; }
    // The lower-third layer when the current slide carries none and it isn't empty, for the journal.
    std::optional<Content> heldLowerThird() const;
    bool lowerThirdCleared() const { return m_lowerThirdCleared; }
    bool hasContent() const { return !m_textCleared && !m_content.regions.isEmpty(); }
    bool hasLowerThird() const { return !m_lowerThirdCleared && !m_lowerThird.regions.isEmpty(); }

    bool hasSlide() const { return currentSlide() != nullptr; }
    QString songTitle() const { return m_live.song.title; }
    QString songId() const { return braceless(m_live.song.id); }
    int slideIndex() const { return m_index; }   // -1 when no slide is showing
    QString slideKey() const;
    // Whether the song slide with this key is the one on air, from whichever service item, service
    // or the library it went live. A repeated group's slides share a key, so all of them count.
    Q_INVOKABLE bool isOnAir(const QString &songId, const QString &slideKey) const;
    // Whether removing the slide from its group would change what's on air: it's the slide on air,
    // or an earlier one in the live slide's group, whose removal renumbers the live slide so its
    // key then names the next slide (#514).
    Q_INVOKABLE bool removingChangesAir(const QString &songId, const QString &slideKey) const;
    // Whether inserting a slide right after this one would change what's on air (#530). It does when
    // this slide is an earlier slide of the live slide's group, because the insert renumbers the live
    // slide.
    Q_INVOKABLE bool insertingAfterChangesAir(const QString &songId, const QString &slideKey) const;
    int slideCount() const { return int(m_live.slides.size()); }
    // The words of the text layer's main text, even while it is cleared. Each output decides what clearing hides
    // (the audience shows nothing; a stage display may keep it). After a media slide it's
    // the lyric still up, so the stage display shows what the audience sees.
    QString currentText() const;
    // The text of the slide next() goes to. When that slide is in another item and has no text,
    // such as a media item or a blank intro, it's that item's title. Empty with no slide showing
    // or at the end.
    QString nextText() const;
    QString currentNotes() const;
    QString groupLabel() const;
    QString groupColor() const;
    // What the stage shows in place of a next slide. At the last slide of the service being run, it is
    // "(end of service)". At the end of a library song or of another service's item, it names the kind of
    // item, such as "(end of reading)". It is empty while there is a next slide, and when no slide is showing.
    QString endText() const;
    // The notes and group of the slide next() goes to, across the service like nextText().
    // Empty with no slide showing or at the end.
    QString nextSlideNotes() const;
    QString nextSlideGroupLabel() const;
    QString nextSlideGroupColor() const;
    // The group after the current one. It's the next slide in the live item with startsGroup set,
    // so a repeat of the same group counts. Past the item's last group, it's the first slide of
    // the next service item with slides. Empty with no slide showing or at the end.
    QString nextArrangementGroupLabel() const;
    QString nextArrangementGroupColor() const;
    // The text layer shown by the slide that next() goes to, across the service like nextText(). A
    // slide that carries no text, such as a media item, leaves the text up now, or shows nothing when
    // the text is cleared. Empty with no slide showing or at the end.
    Content nextContent() const;
    // The background enterSlide() would pick for that slide, in backgroundId()'s format: its own,
    // else the service default when the layer is empty, else the one up now unless it's cleared.
    // It isn't checked against the media folder. Empty for none, with no slide showing, or at the end.
    QString nextBackgroundId() const { return nextBackground().toString(); }
    // That background's color "#RRGGBB" when it's a solid color (#399), else empty.
    QString nextBackgroundColor() const { return nextBackground().color(); }
    bool textCleared() const { return m_textCleared; }
    bool backgroundCleared() const { return m_background.cleared; }
    bool backgroundPaused() const { return m_background.paused; }
    QString backgroundId() const { return m_background.background.toString(); }
    QString backgroundAlert() const { return m_backgroundAlert; }
    QUuid serviceId() const { return m_serviceId; }
    QUuid itemId() const { return m_live.id(); }
    QString serviceIdString() const { return braceless(m_serviceId); }
    QString itemIdString() const { return braceless(m_live.id()); }
    int itemIndex() const;
    QUuid liveServiceId() const { return m_liveService; }
    QString liveServiceIdString() const { return braceless(m_liveService); }
    Origin origin() const;
    // A service item from no service is live. This is a looked-up passage (#416).
    bool fromNoService() const { return m_live.source && m_liveService.isNull(); }
    int nextItemIndex() const;
    int nextSlideIndex() const;
    QString nextItemIdString() const;
    QString heldBack() const { return m_heldBack; }
    Cover cover() const { return m_cover; }
    QString logoId() const { return braceless(m_logo); }
    QUrl logoSource() const { return m_logoSource; }
    QString logoAlert() const { return m_logoAlert; }

signals:
    void changed();
    // Sent when Next, a click, a cue or any other command takes a slide live, even if that slide was
    // already live. It comes after changed(). Clearing, covering, editing the live item and restore()
    // don't send it. It ends a test pattern (#426) and starts the slide's time (#377).
    void slideWentLive();
    // Sent when Clear All runs, even if everything was already clear and changed() isn't sent. Clear All
    // is the panic action, so it also ends a test pattern (#426), which isn't live state.
    void allCleared();
    // Sent when pickBackground() takes a background, even if it was already live and changed() isn't
    // sent. It comes after changed(). Picking the file on screen again restarts its time (#574).
    void backgroundPicked();
    // Sent after a slide's macro ran because the slide was taken live (#604). `steps` says what each step did.
    // `did` is false if no step had anything to do. If a macro that the operator ran took the slide live, this
    // signal comes before that macro's changed(), so a handler must be quick.
    void slideMacroRan(const QString &macroId, bool did, const QList<visualis::StepRun> &steps);
    void operatorTransitionsChanged();
    // A song wasn't taken live because it's too big to expand; for the operator.
    void refused(const QString &reason);

private:
    // The changed() and slideWentLive() signals that wait while there's a Batch.
    void sendChanged();
    void sendSlideWentLive();
    void noteHistory();
    // Announces the slide that was just taken live. Also runs its macro (#604) if `another` slide was live
    // before it. Every way of taking a slide live ends with this call. The outputs get the slide and its macro
    // as one change, and the macro's steps come after the slide.
    void sendSlide(bool another);
    // The saved macro that the live slide runs, or none.
    std::optional<Macro> slideMacro() const;
    // Whether slide `index` of the service item `item` is the slide that is live now. Returns false for a library
    // song, because its slides run no macro.
    bool isLiveSlide(const LiveItem &item, int index) const;
    // The slide's index and the live slide's index, when the slide is in the live slide's group of the
    // live song; nullopt otherwise.
    std::optional<std::pair<int, int>> placeInLiveGroup(const QString &songId, const QString &slideKey) const;
    // A step next() takes: within the live item, or to item `item` of the service.
    struct Step {
        bool inLiveItem;
        int item;
        int slide;
    };
    // Where next() goes; none at the end.
    std::optional<Step> nextStep() const;
    // Where takeAutoStep() goes, or none for Stay.
    std::optional<Step> resolveAutoStep(SlideAdvance::Then then) const;
    const LiveSlide &slideAt(const Step &step) const;
    void take(const Step &step);
    BackgroundRef nextBackground() const;
    // The first slide of the next service item with slides. With nothing live, it's the first
    // slide of the service's first item with slides. None at the end, or when the live item isn't
    // in the service.
    std::optional<Step> firstOfNextItem() const;
    // Where the group after the current one starts. None at the end.
    std::optional<Step> nextArrangementGroupStep() const;
    // The slide `step` goes to, for the stage's look-ahead sources. Null when there is none or
    // when no slide is showing.
    const LiveSlide *lookAhead(const std::optional<Step> &step) const;
    bool moveTo(int n);
    // Makes `id` the service being run, with `items`, without touching what's live.
    void takeService(const QUuid &id, const QList<LiveItem> &items, const BackgroundRef &defaultBackground);
    // False, after refused(), when the item can't be shown.
    bool acceptable(const LiveItem &item);
    // Swaps in `item` as the live one, clamping the slide index to its slides.
    void replaceLive(const LiveItem &item);
    void showItem(int n, int slide);
    // Puts `item` live at `index` (-1 for none) and emits changed().
    void enterItem(const LiveItem &item, int index);
    // Copies `item`'s run settings, and Planning Center's length, to the live item. Doesn't emit changed().
    void takeRunSettings(const ServiceItem &item);
    // Applies the layers the current slide carries: its content (un-clearing the text), its
    // background, or the service default into an empty layer. An automatic step leaves an empty layer
    // empty, and so does a slide that the step's macro takes live. Doesn't emit changed().
    void enterSlide();
    // The current slide's content becomes the text layer; with no slide it empties. A slide
    // carrying none (a media or lower-third item) leaves it.
    void takeContent();
    // The live item's song, for the layer its slide fills (Content::song). Other items have none.
    std::optional<LayerSong> layerSong() const;
    // The current slide's lower third becomes the lower-third layer; a slide carrying none leaves it.
    void takeLowerThird();
    // The text layer after entering `s`. It is the slide's content, or the layer up now for a slide
    // that carries no text.
    Content contentAfter(const LiveSlide &s) const;
    // Whether cleared text stays cleared on entering `s`. Only a slide that carries no text keeps it
    // cleared.
    bool keepsTextCleared(const LiveSlide &s) const;
    // The background that entering `s`, a slide of `item`, takes: its own, else the service default
    // when the layer is empty and the default isn't `failedDefault`. None leaves the layer alone.
    std::optional<SlideBackground> backgroundFor(const LiveSlide &s, const LiveItem &item,
                                                 const BackgroundRef &failedDefault) const;
    const LiveSlide *currentLiveSlide() const;
    // The background transition of the template the live slide renders with (#531).
    const Transition &pickTransition() const;
    // setBackground() without changed().
    bool takeBackground(const BackgroundRef &background, const Transition &transition, const QUuid &playlist = {});
    // The operator's transition for `layer`, kept while it's unset (#414).
    Transition &rememberedTransition(Layer layer);
    const Transition &rememberedTransition(Layer layer) const;
    void rememberOperatorTransition(Layer layer, const Transition &transition, bool on);
    // Applies `layer` if its asset passes the check; otherwise leaves the layer and sets the
    // alert. Doesn't emit changed().
    bool applyBackground(const BackgroundLayer &layer);
    // Checks the logo's file and sets logoSource, or logoAlert when it fails. Doesn't emit
    // changed(); returns whether either changed.
    bool refreshLogo();
    static QString braceless(const QUuid &id) { return id.isNull() ? QString() : id.toString(QUuid::WithoutBraces); }

    LiveItem m_live;   // its id is the service item's, null for a library song
    int m_index = -1;
    bool m_inAutoStep = false;
    bool m_inSlideMacro = false;   // a slide that goes live now doesn't run its macro, so no two slides loop
    bool m_textCleared = false;
    Content m_content;   // the text layer shown, which a media or lower-third slide leaves up
    bool m_lowerThirdCleared = false;
    Content m_lowerThird;   // the lower-third layer shown (#385), independent of content and background
    BackgroundLayer m_background;
    Transitions m_operator;              // each layer's operator transition, remembered while unset
    bool m_operatorOn[2] = {false, false};   // by Layer
    BackgroundRef m_serviceDefault;
    BackgroundRef m_failedDefault;   // a default the player couldn't show; not filled again until it changes or a new item goes live
    QString m_backgroundAlert;
    MediaCheckFn m_check;
    std::function<bool(SequenceStep)> m_stepBackground;
    std::function<bool()> m_toggleSlideTimer;
    std::function<bool(const QUuid &)> m_chooseStageLayout;
    MacroList m_macros;
    int m_batches = 0;
    bool m_changeHeld = false;
    bool m_slideHeld = false;
    History m_history;
    History m_historyAtSlide;
    Layers m_noted;       // the cleared layers and the live item when m_history was last counted
    QUuid m_notedItem;
    GroupMatcher m_groups;
    QString m_heldBack;
    QUuid m_serviceId;
    QUuid m_liveService;   // the service m_live came from; null for a library song
    QList<LiveItem> m_items;
    Cover m_cover = Cover::None;
    QUuid m_showing;              // the background on screen, as the player reports it (#506)
    bool m_showingLoops = false;  // whether its video loops
    QUuid m_logo;
    QUrl m_logoSource;
    QString m_logoAlert;
    ItemClock m_itemClock;
    std::function<QDateTime()> m_now = [] { return QDateTime::currentDateTimeUtc(); };
    StageMessageState *const m_stageMessage;
    StageTimerState *const m_stageTimer;
    PropState *const m_props;
};

} // namespace visualis
