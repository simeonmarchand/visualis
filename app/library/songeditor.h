#pragma once

#include "library/edithistory.h"
#include "library/library.h"
#include "library/slidesession.h"
#include "live/airguard.h"
#include "live/slidechange.h"
#include "song/grouplist.h"
#include "song/song.h"
#include "song/songstore.h"
#include "template/boxgeometry.h"
#include "template/template.h"

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <optional>
#include <QtQml/qqmlregistration.h>

class SongLibrary;

// Edits one song for the song editor window (#44, plan W3). Every change saves to the
// library at once (plan 5.9: no Save button). What's live isn't changed: the outputs keep
// the version that was taken live until it's taken live again, so an edit never moves the
// screen mid-song. Its slides are a SlideSession (#181), so the slide editor shell edits them;
// the rest (credits, groups' backgrounds, arrangements) is Edit's Song tab.
class SongEditor : public SlideSession
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString songId READ songId WRITE setSongId NOTIFY changed)
    // fieldsReset (and titleChanged with it) is signalled only when the values change (load, an
    // edit applied, a refused save reloaded), not on every save attempt, so a field being typed
    // in isn't reset under the cursor.
    // The credits, keyed by kCreditFields: ccliNumber, authors, copyright, artist, album,
    // publisher and year. setCredits takes the same map.
    Q_PROPERTY(QVariantMap credits READ credits NOTIFY fieldsReset)
    // The lyrics as text. Signalled only when the text should be replaced (load, a group
    // renamed from the list), not after each typed edit, so the cursor stays put.
    Q_PROPERTY(QString lyrics READ lyrics NOTIFY lyricsReset)
    // {id, label, color, slideCount, arranged, backgroundId}
    Q_PROPERTY(QVariantList groups READ groups NOTIFY changed)
    // {id, name, isDefault}
    Q_PROPERTY(QVariantList arrangements READ arrangements NOTIFY changed)
    // The arrangement shown and edited; "" for the play order without one.
    Q_PROPERTY(QString arrangementId READ arrangementId WRITE selectArrangement NOTIFY changed)
    // {groupId, label, color} per step of that arrangement.
    Q_PROPERTY(QVariantList sequence READ sequence NOTIFY changed)
    // previewSlides follow that arrangement's order; a group's repeats share a key, and
    // `overrides` counts the template properties a slide overrides.
    // groupSlides (Reflow, #185): the same, but each group once, in the song's group order.
    Q_PROPERTY(QVariantList groupSlides READ groupSlides NOTIFY changed)
    Q_PROPERTY(QString templateTransitionText READ templateTransitionText NOTIFY changed)
    // The template it shows with (#94); the built-in's id when it has none of its own.
    Q_PROPERTY(QString templateId READ templateId WRITE setTemplateId NOTIFY changed)
    // The song's default background (#99): an asset id, a color "#RRGGBB" (#399), or "" for none.
    // A group's background, in `groups`, overrides it. Setting anything else changes nothing.
    Q_PROPERTY(QString backgroundId READ backgroundId WRITE setBackgroundId NOTIFY changed)
    // The song's artwork as a media asset id, or "" for none (#403).
    Q_PROPERTY(QString artworkId READ artworkId WRITE setArtworkId NOTIFY changed)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // Edit > Undo and Redo (#404) step through the song's edits since it opened and save each
    // step. Opening another song, or a change to this song outside the editor, resets the history.
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY historyChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY historyChanged)
    // Whether the slide clipboard holds a slide to paste (#530).
    Q_PROPERTY(bool hasCopiedSlide READ hasCopiedSlide NOTIFY slideClipboardChanged)

public:
    static constexpr int kSaveDelayMs = 150;   // style edits save at most this often

    explicit SongEditor(QObject *parent = nullptr);
    ~SongEditor() override;

    QString songId() const;
    QString documentId() const override { return songId(); }
    void setSongId(const QString &id);
    bool loaded() const override { return !m_song.id.isNull(); }
    QString title() const override { return m_song.title; }
    QVariantMap credits() const;
    QString lyrics() const;
    QVariantList groups() const;
    QVariantList arrangements() const;
    QString arrangementId() const;
    void selectArrangement(const QString &id);
    QVariantList sequence() const;
    QVariantList previewSlides() const override;
    QVariantList groupSlides() const;
    QString templateId() const;
    void setTemplateId(const QString &id);
    QString backgroundId() const;
    void setBackgroundId(const QString &id);
    QString artworkId() const;
    void setArtworkId(const QString &id);
    QStringList selectedKeys() const override;
    QString activeSlideKey() const override;
    QVariantList regions() const override;
    double safeAreaX() const override;
    double safeAreaY() const override;
    QString templateTransitionText() const;
    bool hasCopiedStyle() const override { return m_hasCopiedStyle; }
    QString regionId() const override { return m_regionId; }
    void selectRegion(const QString &id) override;
    QVariantMap slideStyle() const override;
    QString slideScaling() const override
    {
        return visualis::textScalingName(visualis::textScaling(firstSelectedStyle().value_or(visualis::RegionStyle{})));
    }
    QStringList overriddenProperties() const override;
    QStringList mixedProperties() const override;
    bool slidesResettable() const override;
    QVariantMap slideSettings() const override;
    QVariantMap slideTransition() const override;
    bool slideTransitionOverridden() const override;
    bool slideTransitionMixed() const override;
    int maxTransitionMs() const override;
    bool slideEnabled() const override;
    bool slideEnabledMixed() const override;
    QString slideBackgroundId() const override;
    bool slideBackgroundMixed() const override;
    QString slideTemplateId() const override;
    QString slideNotes() const override;
    bool slideNotesMixed() const override;
    int maxSlideNotesLength() const override;
    bool regionTakesSlideText() const override;
    bool slideRegionTextOverridden() const override;
    QStringList warnings() const { return m_warnings; }
    QString error() const { return m_error; }
    bool canUndo() const { return m_history.canUndo() || hasRefusedEdit(); }
    bool canRedo() const { return m_history.canRedo(); }
    bool hasCopiedSlide() const { return m_copiedSlide.has_value(); }

    // Restores the song to its state before the last edit, or after the last undone edit, selects
    // the slides that edit changed, and saves the song. The editor records an edit once the
    // library keeps it, either saved or waiting on a busy library. It doesn't record an edit the
    // library refuses. If the library's copy changed outside the editor, the editor shows that
    // copy and resets its history instead, so an undo never overwrites another program's change.
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    // Call this before undoChangesAir() or redoChangesAir(). It saves a waiting style edit, because a refused
    // save clears the history.
    Q_INVOKABLE void prepareUndo() { flush(); }
    // Whether undo() or redo() would take the live slide off the screen (#594). Calling these doesn't change the
    // song or its history.
    Q_INVOKABLE bool undoChangesAir(const OnAir &onAir) const;
    Q_INVOKABLE bool redoChangesAir(const OnAir &onAir) const;
    // Ends the undo step that Reflow's typing is adding to. Reflow calls this when the text
    // cursor moves to another slide or the text loses focus, so the next typing is a new step.
    Q_INVOKABLE void endTypingStep();

    Q_INVOKABLE void setTitle(const QString &title);
    // Sets each credit named in `fields` to its trimmed value. The names are the keys of
    // `credits`. Credits missing from `fields` keep their values. Logs any unknown name.
    Q_INVOKABLE void setCredits(const QVariantMap &fields);
    Q_INVOKABLE void applyLyrics(const QString &text);
    // Like applyLyrics, but if the library doesn't take the save, the song stays as it was and nothing is
    // tried again. Reflow's typing uses it (#581): by the time of another try, the song can be live.
    visualis::SongStore::Result saveLyrics(const QString &text, visualis::Library::Transaction::Lock lock);
    // The key of the slide a cursor at `position` in lyrics text is on, as applyLyrics reads
    // the text; "" if the song has no such slide (yet).
    Q_INVOKABLE QString slideKeyAt(const QString &text, int position) const;
    // The reverse lookup: the position where that slide's block starts in the text. A group's first slide
    // starts at the group's header. Returns -1 if the text doesn't have the slide. Also returns -1 while
    // the text has a group, or a slide of this group, added or removed that isn't applied yet.
    Q_INVOKABLE int slideStart(const QString &text, const QString &key) const;

    Q_INVOKABLE void renameGroup(const QString &id, const QString &label);
    Q_INVOKABLE void setGroupColor(const QString &id, const QString &color);
    // `backgroundId` is an asset id, a color "#RRGGBB" (#399), or "" for none. Anything else
    // changes nothing.
    Q_INVOKABLE void setGroupBackground(const QString &id, const QString &backgroundId);
    Q_INVOKABLE void removeGroup(const QString &id);

    // Default arguments here must match SlideSession's: QML calls get the base's, C++ calls
    // on a SongEditor get these.
    // Direct per-slide CRUD (#177), keeping Group::slides and Group::slideOverrides in
    // lockstep (ADR 0002) and emitting lyricsReset so Reflow stays in sync.
    // Adds a blank slide to `groupId` after `afterIndex` (-1: at the end). Empty `groupId`
    // uses the active slide's group, or creates "Verse 1" if the song has no groups. Returns
    // the new slide's key, or "".
    QString addSlide(const QString &groupId = {}, int afterIndex = -1) override;
    // Adds a new group with one blank slide (defaulting color by label when empty), appends
    // it to the shown arrangement if one is active, selects its slide 0, returns its group id.
    // If the song already has a group of the label's kind and language, an unnumbered label
    // gets the next number, so "Verse" becomes "Verse 2".
    QString addGroup(const QString &label, const QString &color = {}) override;
    // Copies the slide's text and slideOverrides right after `key`; returns the copy's key.
    QString duplicateSlide(const QString &key) override;
    // The session's slide clipboard (#530). Opening another song doesn't clear it, so a slide copied
    // in one song can be pasted into another. Copy keeps the slide's text and the overrides it shows,
    // as duplicateSlide does.
    bool copySlide(const QString &key) override;
    // Inserts the copied slide right after `afterKey` in its group and selects it. Returns the new
    // slide's key, or "" if nothing is copied or `afterKey` names no slide.
    QString pasteSlide(const QString &afterKey) override;
    // Copies the slide, then removes it. If the removal fails, the clipboard keeps its previous contents.
    bool cutSlide(const QString &key) override;
    // The slide's text, from any group, including a group the arrangement leaves out. "" if the song
    // has no such slide.
    Q_INVOKABLE QString slideText(const QString &key) const;
    // Removes the slide and its parallel override; removes the group if it was its last slide.
    bool removeSlide(const QString &key) override;
    // Moves the slide and its parallel override to `targetGroupId` at `targetIndex`.
    Q_INVOKABLE bool moveSlide(const QString &key, const QString &targetGroupId, int targetIndex);
    // Replaces one slide's text in place without touching its slideOverrides.
    bool setSlideText(const QString &key, const QString &text) override;
    // Sets one slide's own text for a fixed-text region in place of the template's text, without
    // touching its lyric. It saves the way style edits do. It refuses any other region, and any
    // text over overrides::kMaxRegionTextLength, and puts the reason in `warnings`. Setting the
    // text the box already shows changes nothing.
    bool setSlideRegionText(const QString &key, const QString &regionId, const QString &text) override;
    void resetSlideRegionText() override;
    // Splits one slide at `cursorPosition` into two slides in the same group, preserving
    // slideOverrides on the first and copying shown overrides to the new second slide.
    Q_INVOKABLE QString splitSlideAt(const QString &key, int cursorPosition);
    // Atomically replaces one slide's text and splits it at `cursorPosition` in a single save.
    QString splitSlideText(const QString &key, const QString &text, int cursorPosition) override;
    // Pure drag/resize preview with optional magnetic center snapping (no mutations or signals)
    // so QML canvas drags stay silky smooth without rebuilding SlideStrip thumbnails mid-drag.
    QVariantMap previewDragFrame(const QRectF &start, int edges, double dx, double dy,
                                 bool snap = true, double snapThresholdX = -1.0,
                                 double snapThresholdY = -1.0, bool keepAspect = false) const override;
    // Drags or resizes the active region's frame on all selected slides with optional magnetic
    // horizontal/vertical center snapping (#178). Returns {frame, snapX, snapY}. Every slide gets the
    // same frame. If a slide's own rotation doesn't allow it, the frame is moved onto the output (#401).
    QVariantMap dragSlideFrame(const QRectF &start, int edges, double dx, double dy,
                               bool snap = true, double snapThresholdX = -1.0,
                               double snapThresholdY = -1.0, bool keepAspect = false) override;
    void resizeSelectedFrame(Qt::Orientation orientation, double size, bool keepAspect) override;
    // Nudges the active region's frame on all selected slides by (dx, dy) fractions.
    QVariantMap nudgeSlideFrame(double dx, double dy, bool snap = false) override;
    // Aligns the active region's frame on all selected slides ("left", "centerH", "right",
    // "top", "centerV", "bottom") within the template's safe area or canvas center (#179).
    void alignSelectedFrame(const QString &edge) override;
    // Resets overrides::placementProperties of the active region on all selected slides to the
    // template's values.
    void resetSlideFrame() override;
    // Copies the given slide's (or active/first selected slide's) shown region style overrides.
    bool copySlideStyle(const QString &key = {}) override;
    // Pastes the copied region style overrides onto all selected slides (replacing known region
    // properties while preserving unknown keys and template constraints).
    bool pasteSlideStyle() override;
    // Atomically updates maxSize (and minSize when fixed or when minSize > maxSize) on all selected slides.
    void setSlideTextSize(double maxSize, bool fixed) override;
    // Sets how each selected slide's text gets its size, from the slide's own maxSize. `scaling` is a name
    // that textScalingFromName accepts. Any other name changes nothing.
    void setSlideScaling(const QString &scaling) override;
    void resetSlideScaling() override;

    // Returns the new arrangement's id.
    Q_INVOKABLE QString addArrangement(const QString &name);
    Q_INVOKABLE void renameArrangement(const QString &id, const QString &name);
    Q_INVOKABLE void removeArrangement(const QString &id);
    Q_INVOKABLE void makeDefaultArrangement(const QString &id);
    // Steps of the shown arrangement. With no arrangement yet, the first change makes a
    // "Default" one from the groups in order.
    Q_INVOKABLE void addStep(const QString &groupId);
    Q_INVOKABLE void removeStep(int index);
    Q_INVOKABLE void moveStep(int index, int delta);

    Q_INVOKABLE bool deleteSong();

    // Selects the slide alone, or with `extend` adds it to the selection or takes it out.
    void selectSlide(const QString &key, bool extend) override;
    void clearSelection() override;
    // Selects each slide that the shown arrangement plays, once (#558). The active slide doesn't change.
    Q_INVOKABLE void selectAllSlides();
    // Overrides one property of the selected region on every selected slide. If the value
    // isn't valid (alone, or with the rest of a slide's style), no slide changes and
    // `warnings` says why. Style edits save on their own, at most every kSaveDelayMs.
    void setSlideProperty(const QString &path, const QVariant &value) override;
    // Back to the template's value, on every selected slide; refused like a set when that
    // would break a rule between properties.
    void resetSlideProperty(const QString &path) override;
    void resetSlides() override;
    QVariantMap boxResets(const QString &regionId) const override;
    bool shownSlidesResettable() const override;
    // Overrides the text transition on every selected slide by `change`, {kind} or {ms} (as in
    // slideTransition). Only what it names changes, so across a mixed selection a new length
    // leaves each slide's kind. Refused like a property. Reset goes back to the template's.
    void setSlideTransition(const QVariantMap &change) override;
    void resetSlideTransition() override;
    // Per-slide metadata (#180): enabled flag, per-slide background override, and stage notes.
    void setSlideEnabled(bool enabled) override;
    void setSlideBackground(const QString &backgroundId) override;
    // Gives the selected slides their own template (#531). It takes precedence over the song's and
    // the service item's template in every service. "" removes it. A template the library doesn't
    // have changes nothing.
    Q_INVOKABLE void setSlideTemplate(const QString &templateId);
    // The five setters above call this.
    void changeSlides(const QVariantMap &change) override;
    // Opens song `songId` and selects only its slides `slideKeys`. Show mode calls it before it acts on
    // slides, for media dropped on a tile (#513, then setSlideBackground) or the right-click menu (#514,
    // #567). The song doesn't change. The first slide becomes the active one. The "main" region is
    // selected if the template has one. It refuses, logs why and leaves Edit as it was if the song or one
    // of the slides doesn't exist. It does the same while a busy save holds the current song, or after the
    // library refused the song's last edit. It also refuses if this call saves the held edit and that save
    // changes the slides of one of their groups, because the tiles are then out of date (#560).
    Q_INVOKABLE bool selectSlidesOf(const QString &songId, const QStringList &slideKeys);
    // Why the last selectSlidesOf refused, worded for the operator, or "" if it selected the slides. Read
    // it right after that call.
    Q_INVOKABLE QString slideRefusal() const { return m_slideRefusal; }
    void setSlideNotes(const QString &notes) override;
    // Shows the library's copy if something outside the editor changed or deleted the song, and then resets
    // the history. Reflow calls this before it saves typing (#581), so it never overwrites a
    // newer copy. Does nothing while an edit here isn't saved yet.
    void refreshFromLibrary();
    // Saves a style edit that's waiting to. False if it couldn't be saved: a busy library keeps
    // the edit and is tried again; any other failure goes back to what's stored. After a
    // lyrics or other edit that didn't save, it's false too: the next whole save that works takes it.
    bool flush() override;

signals:
    void emptied();   // the song was deleted and no other was picked meanwhile
    void lyricsReset();
    // Emitted when the library saves a whole-song edit that it was too busy for or refused before. Show
    // listed the stored song until then, so a slide key from Show can now name another slide (#560).
    void heldEditSaved();
    void historyChanged();
    void slideClipboardChanged();

private:
    SongLibrary *library() const;
    void followLibrary();   // the library's template and license changes, once it's known
    // The library closed, another opened, or a restore replaced it.
    void libraryReplaced();
    // Saves this song's pending edits before another song opens. Returns false while a busy library
    // holds an edit to this song. The editor then stays on this song.
    bool leaveSong();
    void showSong(const std::optional<visualis::Song> &song, const QString &error);
    // The church's group list, which gives new groups their colors (#429).
    const visualis::GroupMatcher &groupList() const;
    visualis::Arrangement *shownArrangement(bool create);
    visualis::TemplateSet templates() const;   // the library's, else only the built-ins
    visualis::Template songTemplate() const;
    // The template that a slide renders with, given its overrides `shown` in the form that
    // slideOverrideAsShown returns. That is the slide's own template (#531), else the song's.
    visualis::Template slideTemplate(const QJsonObject &shown) const;
    // The template the inspector shows (#544). It is the first selected slide's template, else the
    // song's.
    visualis::Template inspectedTemplate() const;
    // `song`'s slides in `arrangement`'s order, as previewSlides lists them.
    QVariantList slidesOf(const visualis::Song &song, const QUuid &arrangement) const;
    // A slide by its group and place in it, so a group's repeats in the play order are one.
    struct SlideRef {
        QUuid group;
        int index = 0;
        bool operator==(const SlideRef &) const = default;
    };
    // The slides that `keys` name in `song`, each once, or nothing if `song` lacks one of them.
    static std::optional<QList<SlideRef>> slidesIn(const visualis::Song &song, const QStringList &keys);
    // Why slides can't be selected or changed now. `why` is for the log and `reason` is for the operator.
    struct Refusal {
        QString why;
        QString reason;
    };
    static Refusal slidesChanged(const QString &why, const QStringList &keys);
    static Refusal libraryBusy();
    // Saves the edits held to this song, before Show changes the slides that `keys` name. If the slides
    // can't change, it returns why.
    std::optional<Refusal> settleForEdit(const QStringList &keys);
    // Retries saving a whole-song edit held by a busy library. Returns false if there are no `slides`, or
    // if the retry saved the edit and that changed a group that one of `slides` is in. Show listed the
    // stored slides until then (#560).
    bool retryKeepsSlides(const std::optional<QList<SlideRef>> &slides);
    using History = visualis::EditHistory<visualis::Song, QList<SlideRef>>;
    // Reflow applies typing 600 ms after each pause, so the gap between two applies is the typing
    // time plus that. Applies within this window make one undo step.
    static constexpr int kTypingMergeMs = 5000;
    // Saves all of m_song. Unless the library refused the save, records the edit with
    // `selectedBefore` as its selection, or else the slides selected now.
    void save(const QString &mergeKey = {}, const std::optional<QList<SlideRef>> &selectedBefore = {},
              qint64 mergeMs = History::kMergeMs);
    // What save() does once the library has answered with `r`.
    void finishSave(const visualis::SongStore::Result &r, const QString &mergeKey,
                    const std::optional<QList<SlideRef>> &selectedBefore, qint64 mergeMs);
    void takeLyrics(const QString &text);   // into m_song, for the two above
    // The group holding the slide, or null if the slide is gone.
    const visualis::Group *groupOf(const SlideRef &slide) const;
    std::optional<SlideRef> parseSlideKey(const QString &key) const { return parseSlideKey(m_song, key); }
    // The slide `key` names in `song`, if `song` has it.
    static std::optional<SlideRef> parseSlideKey(const visualis::Song &song, const QString &key);
    bool commitSlideMutation(visualis::Song &&candidate, const QList<SlideRef> &nextSelection);
    // A slide's text and the overrides it shows, as Duplicate and the slide clipboard copy it.
    struct CopiedSlide {
        QString text;
        QJsonObject overrides;
    };
    CopiedSlide slideAt(const SlideRef &ref) const;
    void setCopiedSlide(CopiedSlide slide);   // signals the first copy
    // Inserts `slide` right after `ref` in `ref`'s group and selects it. Returns the new slide's key,
    // or "" if the insert fails.
    QString insertSlideAfter(const SlideRef &ref, const CopiedSlide &slide);
    QList<QJsonObject> overridesOf(const QList<SlideRef> &slides) const;
    QList<QJsonObject> selectedOverrides() const { return overridesOf(m_selected); }
    // The selected slides, or the active slide if none is selected.
    QList<SlideRef> shownSlides() const;
    // The slides in `slides` whose template has the region.
    QList<QJsonObject> overridesWithRegion(const QList<SlideRef> &slides, const QString &regionId) const;
    visualis::SlideSettings selectedSettings() const;
    // Those of the selected slides whose template has the selected region: the ones a region edit
    // or reset changes (#544).
    QList<QJsonObject> selectedOverridesWithRegion() const;
    void pruneSelection();   // slides that are gone
    // Applies `edit` to every selected slide's override, or to none: refused when `edit`
    // returns a reason, or when a slide's style would break a rule between properties it
    // didn't break before. Returns false if refused (or unloaded).
    bool editSelected(const std::function<QString(QJsonObject &)> &edit, const QString &mergeKey = {});
    // Does the same for `slides`, which need not be the selection. When the edit goes through,
    // `notes` become the warnings.
    bool editSlides(const QList<SlideRef> &slides, const std::function<QString(QJsonObject &)> &edit,
                    const QString &mergeKey = {}, const QStringList &notes = {});
    // Applies an edit of the selected region, like editSelected, to each selected slide whose
    // template has that region (#544). `edit` receives the slide's template. Slides whose template
    // lacks the region keep their values, and the warnings give their count. Returns false when no
    // selected slide has the region.
    bool editSelectedRegion(const std::function<QString(QJsonObject &, const visualis::Template &)> &edit,
                            const QString &mergeKey = {});
    // Moves the selected region's frame in `o` onto the output if its rotation there doesn't allow it.
    // An edit that changes the rotation, or pastes a style, calls this last, so it's all one undo step (#401).
    QString keepFrameOnOutput(QJsonObject &o, const visualis::Template &t) const;
    // Returns the selected region's style as the first selected slide shows it.
    std::optional<visualis::RegionStyle> firstSelectedStyle() const;
    // The only place where the inspector follows its template (#544). It runs on every
    // selectionChanged, which also fires after every `changed`. It moves m_regionId to a region
    // that template has, and emits inspectedTemplateChanged when the template differs from the last
    // one announced.
    void followInspectedTemplate();
    void fitArrangement();   // m_arrangement to one the song has, or the one it opens with
    void styleEdited(const QString &mergeKey, const QStringList &notes = {});
    // Drags, nudges and size field changes that move the same box make one undo step while they
    // come in quick succession.
    QString frameMergeKey() const { return QStringLiteral("frame:") + m_regionId; }

    void resetHistory();   // another song, or another copy of this one
    void showStep(std::optional<History::Step> step);
    // Saves a pending edit, then compares the library's copy with m_song. If something outside the
    // editor changed or deleted the song, shows the library's copy and returns true. `changed` is the
    // error to show for a changed song.
    bool takeOutsideChange(const QString &changed);
    // Shows the library's copy with `error` and resets the history. If the library has no copy,
    // the song was deleted.
    void showStored(const std::optional<visualis::Song> &stored, const QString &error);

    // What of m_song the library doesn't have yet.
    enum class Pending {
        None,
        Style,         // a style edit, saved when m_styleSave runs
        StyleBusy,     // that save found the library busy; m_styleSave retries, backing off
        SongBusy,      // a whole save found it busy; m_songRetry retries it, backing off
        SongRefused,   // a whole save was refused; the next one that works takes it
    };
    // Drives the timers from `next`, then opens or drops the song picked meanwhile. Set
    // m_error first: it says whether a save that ended was refused.
    void setPending(Pending next);
    bool holdsBusyEdit() const;   // an edit the busy library hasn't taken yet keeps the editor here
    // A whole-song edit the library refused, in m_song but not in the history, which undo drops.
    bool hasRefusedEdit() const;
    void openWantedSong();        // the song picked while a busy save held the editor here

    visualis::Song m_song;
    QUuid m_arrangement;
    QStringList m_warnings;
    QString m_error;
    QString m_slideRefusal;   // slideRefusal()
    bool m_followsTemplates = false;   // connected to the library's templatesChanged
    QPointer<SongLibrary> m_library;   // for the last save, after the QML engine is gone
    QList<SlideRef> m_selected;
    QString m_regionId = QStringLiteral("main");
    visualis::Template m_inspectedTemplate;   // what inspectedTemplateChanged last announced
    bool m_hasCopiedStyle = false;
    QJsonObject m_copiedRegionStyle;
    std::optional<CopiedSlide> m_copiedSlide;
    Pending m_pending = Pending::None;
    QTimer m_styleSave;
    QTimer m_songRetry;
    std::optional<QString> m_wantedSongId;   // picked while a busy save kept the editor on this song
    History m_history;
};
