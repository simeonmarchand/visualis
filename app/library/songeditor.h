#pragma once

#include "song/song.h"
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
// screen mid-song.
class SongEditor : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString songId READ songId WRITE setSongId NOTIFY changed)
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    // Signalled only when the values change (load, an edit applied, a refused save reloaded),
    // not on every save attempt, so a field being typed in isn't reset under the cursor.
    Q_PROPERTY(QString title READ title NOTIFY fieldsReset)
    Q_PROPERTY(QString ccliNumber READ ccliNumber NOTIFY fieldsReset)
    Q_PROPERTY(QString authors READ authors NOTIFY fieldsReset)
    Q_PROPERTY(QString copyright READ copyright NOTIFY fieldsReset)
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
    // {key, groupId, indexInGroup, text, groupLabel, groupColor, content, overrides} per
    // slide, in that arrangement's order. `key` names the slide (a group's repeats share it);
    // `overrides` counts the template properties it overrides.
    Q_PROPERTY(QVariantList previewSlides READ previewSlides NOTIFY changed)
    // Per-slide style (#95, plan 5.4): the slides selected, by key, and the region edited.
    // selectionChanged also follows every `changed`.
    Q_PROPERTY(QStringList selectedKeys READ selectedKeys NOTIFY selectionChanged)
    // The primary slide shown on the Edit stage (#177): first selected slide, or the first
    // slide in play order when nothing is explicitly selected ("" when the song has none).
    Q_PROPERTY(QString activeSlideKey READ activeSlideKey NOTIFY selectionChanged)
    // {id, name} per region of the song's template.
    Q_PROPERTY(QVariantList regions READ regions NOTIFY changed)
    Q_PROPERTY(double safeAreaX READ safeAreaX NOTIFY changed)
    Q_PROPERTY(double safeAreaY READ safeAreaY NOTIFY changed)
    Q_PROPERTY(QString templateTransitionText READ templateTransitionText NOTIFY changed)
    Q_PROPERTY(bool hasCopiedStyle READ hasCopiedStyle NOTIFY styleClipboardChanged)
    Q_PROPERTY(QString regionId READ regionId WRITE selectRegion NOTIFY selectionChanged)
    // The first selected slide's style in that region, as it shows, with the template JSON's
    // keys (as TemplateEditor::style).
    Q_PROPERTY(QVariantMap slideStyle READ slideStyle NOTIFY selectionChanged)
    // The paths ("color", "shadow.opacity") any selected slide overrides, and those whose
    // value differs between the selected slides.
    Q_PROPERTY(QStringList overriddenProperties READ overriddenProperties NOTIFY selectionChanged)
    Q_PROPERTY(QStringList mixedProperties READ mixedProperties NOTIFY selectionChanged)
    // The first selected slide's text transition (#96) as it shows, {kind, ms}; whether any
    // selected slide overrides it, and whether they differ.
    Q_PROPERTY(QVariantMap slideTransition READ slideTransition NOTIFY selectionChanged)
    Q_PROPERTY(bool slideTransitionOverridden READ slideTransitionOverridden NOTIFY selectionChanged)
    Q_PROPERTY(bool slideTransitionMixed READ slideTransitionMixed NOTIFY selectionChanged)
    Q_PROPERTY(int maxTransitionMs READ maxTransitionMs CONSTANT)
    // Per-slide metadata stored in Group::slideOverrides (#180, ADR 0002).
    Q_PROPERTY(bool slideEnabled READ slideEnabled NOTIFY selectionChanged)
    Q_PROPERTY(bool slideEnabledMixed READ slideEnabledMixed NOTIFY selectionChanged)
    Q_PROPERTY(QString slideBackgroundId READ slideBackgroundId NOTIFY selectionChanged)
    Q_PROPERTY(bool slideBackgroundMixed READ slideBackgroundMixed NOTIFY selectionChanged)
    Q_PROPERTY(QString slideNotes READ slideNotes NOTIFY selectionChanged)
    Q_PROPERTY(bool slideNotesMixed READ slideNotesMixed NOTIFY selectionChanged)
    Q_PROPERTY(int maxSlideNotesLength READ maxSlideNotesLength CONSTANT)
    // The template it shows with (#94); the built-in's id when it has none of its own.
    Q_PROPERTY(QString templateId READ templateId WRITE setTemplateId NOTIFY changed)
    // The song's default background (#99), "" for none. A group's, in `groups`, wins over it.
    Q_PROPERTY(QString backgroundId READ backgroundId WRITE setBackgroundId NOTIFY changed)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    static constexpr int kSaveDelayMs = 150;   // style edits save at most this often

    explicit SongEditor(QObject *parent = nullptr);
    ~SongEditor() override;

    QString songId() const;
    void setSongId(const QString &id);
    bool loaded() const { return !m_song.id.isNull(); }
    QString title() const { return m_song.title; }
    QString ccliNumber() const { return m_song.credits.ccliNumber; }
    QString authors() const { return m_song.credits.authors; }
    QString copyright() const { return m_song.credits.copyright; }
    QString lyrics() const;
    QVariantList groups() const;
    QVariantList arrangements() const;
    QString arrangementId() const;
    void selectArrangement(const QString &id);
    QVariantList sequence() const;
    QVariantList previewSlides() const;
    QString templateId() const;
    void setTemplateId(const QString &id);
    QString backgroundId() const;
    void setBackgroundId(const QString &id);
    QStringList selectedKeys() const;
    QString activeSlideKey() const;
    QVariantList regions() const;
    double safeAreaX() const;
    double safeAreaY() const;
    QString templateTransitionText() const;
    bool hasCopiedStyle() const { return m_hasCopiedStyle; }
    QString regionId() const { return m_regionId; }
    void selectRegion(const QString &id);
    QVariantMap slideStyle() const;
    QStringList overriddenProperties() const;
    QStringList mixedProperties() const;
    QVariantMap slideTransition() const;
    bool slideTransitionOverridden() const;
    bool slideTransitionMixed() const;
    static int maxTransitionMs();
    bool slideEnabled() const;
    bool slideEnabledMixed() const;
    QString slideBackgroundId() const;
    bool slideBackgroundMixed() const;
    QString slideNotes() const;
    bool slideNotesMixed() const;
    static int maxSlideNotesLength();
    QStringList warnings() const { return m_warnings; }
    QString error() const { return m_error; }

    Q_INVOKABLE void setTitle(const QString &title);
    Q_INVOKABLE void setCredits(const QString &ccliNumber, const QString &authors, const QString &copyright);
    Q_INVOKABLE void applyLyrics(const QString &text);

    Q_INVOKABLE void renameGroup(const QString &id, const QString &label);
    Q_INVOKABLE void setGroupColor(const QString &id, const QString &color);
    Q_INVOKABLE void setGroupBackground(const QString &id, const QString &assetId);
    Q_INVOKABLE void removeGroup(const QString &id);

    // Direct per-slide CRUD (#177), keeping Group::slides and Group::slideOverrides in
    // lockstep (ADR 0002) and emitting lyricsReset so Reflow stays in sync.
    // Adds a blank slide to `groupId` after `afterIndex` (-1: at the end). Empty `groupId`
    // uses the active slide's group, or creates "Verse 1" if the song has no groups. Returns
    // the new slide's key, or "".
    Q_INVOKABLE QString addSlide(const QString &groupId = {}, int afterIndex = -1);
    // Adds a new group with one blank slide (defaulting color by label when empty), appends
    // it to the shown arrangement if one is active, selects its slide 0, returns its group id.
    Q_INVOKABLE QString addGroup(const QString &label, const QString &color = {});
    // Copies the slide's text and slideOverrides right after `key`; returns the copy's key.
    Q_INVOKABLE QString duplicateSlide(const QString &key);
    // Removes the slide and its parallel override; removes the group if it was its last slide.
    Q_INVOKABLE bool removeSlide(const QString &key);
    // Moves the slide and its parallel override to `targetGroupId` at `targetIndex`.
    Q_INVOKABLE bool moveSlide(const QString &key, const QString &targetGroupId, int targetIndex);
    // Replaces one slide's text in place without touching its slideOverrides.
    Q_INVOKABLE bool setSlideText(const QString &key, const QString &text);
    // Splits one slide at `cursorPosition` into two slides in the same group, preserving
    // slideOverrides on the first and copying shown overrides to the new second slide.
    Q_INVOKABLE QString splitSlideAt(const QString &key, int cursorPosition);
    // Atomically replaces one slide's text and splits it at `cursorPosition` in a single save.
    Q_INVOKABLE QString splitSlideText(const QString &key, const QString &text, int cursorPosition);
    // Pure drag/resize preview with optional magnetic center snapping (no mutations or signals)
    // so QML canvas drags stay silky smooth without rebuilding SlideStrip thumbnails mid-drag.
    Q_INVOKABLE QVariantMap previewDragFrame(const QRectF &start, int edges, double dx, double dy,
                                             bool snap = true, double snapThresholdX = -1.0,
                                             double snapThresholdY = -1.0) const;
    // Drags or resizes the active region's frame on all selected slides with optional magnetic
    // horizontal/vertical center snapping (#178). Returns {frame, snapX, snapY}.
    Q_INVOKABLE QVariantMap dragSlideFrame(const QRectF &start, int edges, double dx, double dy,
                                           bool snap = true, double snapThresholdX = -1.0,
                                           double snapThresholdY = -1.0);
    // Nudges the active region's frame on all selected slides by (dx, dy) fractions.
    Q_INVOKABLE QVariantMap nudgeSlideFrame(double dx, double dy, bool snap = false);
    // Aligns the active region's frame on all selected slides ("left", "centerH", "right",
    // "top", "centerV", "bottom") within the template's safe area or canvas center (#179).
    Q_INVOKABLE void alignSelectedFrame(const QString &edge);
    // Resets only frame.x/y/w/h on the active region of all selected slides back to the template.
    Q_INVOKABLE void resetSlideFrame();
    // Copies the given slide's (or active/first selected slide's) shown region style overrides.
    Q_INVOKABLE bool copySlideStyle(const QString &key = {});
    // Pastes the copied region style overrides onto all selected slides (replacing known region
    // properties while preserving unknown keys and template constraints).
    Q_INVOKABLE bool pasteSlideStyle();
    // Atomically updates maxSize (and minSize when fixed or when minSize > maxSize) on all selected slides.
    Q_INVOKABLE void setSlideTextSize(double maxSize, bool fixed);
    // Switches all selected slides between Fixed (minSize == each slide's maxSize) and Shrink to Fit.
    Q_INVOKABLE void setSlideFixedScaling(bool fixed);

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
    Q_INVOKABLE void selectSlide(const QString &key, bool extend);
    Q_INVOKABLE void clearSelection();
    // Overrides one property of the selected region on every selected slide. If the value
    // isn't valid (alone, or with the rest of a slide's style), no slide changes and
    // `warnings` says why. Style edits save on their own, at most every kSaveDelayMs.
    Q_INVOKABLE void setSlideProperty(const QString &path, const QVariant &value);
    // Back to the template's value, on every selected slide; refused like a set when that
    // would break a rule between properties.
    Q_INVOKABLE void resetSlideProperty(const QString &path);
    Q_INVOKABLE void resetSlides();
    // Overrides the text transition on every selected slide by `change`, {kind} or {ms} (as in
    // slideTransition). Only what it names changes, so across a mixed selection a new length
    // leaves each slide's kind. Refused like a property. Reset goes back to the template's.
    Q_INVOKABLE void setSlideTransition(const QVariantMap &change);
    Q_INVOKABLE void resetSlideTransition();
    // Per-slide metadata (#180): enabled flag, per-slide background override, and stage notes.
    Q_INVOKABLE void setSlideEnabled(bool enabled);
    Q_INVOKABLE void setSlideBackground(const QString &assetId);
    Q_INVOKABLE void setSlideNotes(const QString &notes);
    // Saves a style edit that's waiting to. False if it couldn't be saved: a busy library keeps
    // the edit and is tried again; any other failure goes back to what's stored. After a
    // lyrics or other edit that didn't save, it's false too: the next whole save that works takes it.
    Q_INVOKABLE bool flush();

signals:
    void changed();
    void fieldsReset();
    void emptied();   // the song was deleted and no other was picked meanwhile
    void lyricsReset();
    void leavingSong();   // about to open another song: apply what hasn't been yet
    void selectionChanged();
    void styleClipboardChanged();

private:
    SongLibrary *library() const;
    visualis::Arrangement *shownArrangement(bool create);
    void save();
    visualis::Template songTemplate() const;
    // A slide by its group and place in it, so a group's repeats in the play order are one.
    struct SlideRef {
        QUuid group;
        int index = 0;
        bool operator==(const SlideRef &) const = default;
    };
    // The group holding the slide, or null if the slide is gone.
    const visualis::Group *groupOf(const SlideRef &slide) const;
    std::optional<SlideRef> parseSlideKey(const QString &key) const;
    bool commitSlideMutation(visualis::Song &&candidate, const QList<SlideRef> &nextSelection);
    QList<QJsonObject> selectedOverrides() const;
    void pruneSelection();   // slides that are gone
    // Applies `edit` to every selected slide's override, or to none: refused when `edit`
    // returns a reason, or when a slide's style would break a rule between properties it
    // didn't break before. Returns false if refused (or unloaded).
    bool editSelected(const std::function<QString(QJsonObject &)> &edit);
    void fitRegion();        // m_regionId to one the song's template has
    void styleEdited();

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
    void openWantedSong();        // the song picked while a busy save held the editor here

    visualis::Song m_song;
    QUuid m_arrangement;
    QStringList m_warnings;
    QString m_error;
    bool m_followsTemplates = false;   // connected to the library's templatesChanged
    QPointer<SongLibrary> m_library;   // for the last save, after the QML engine is gone
    QList<SlideRef> m_selected;
    QString m_regionId = QStringLiteral("main");
    bool m_hasCopiedStyle = false;
    QJsonObject m_copiedRegionStyle;
    Pending m_pending = Pending::None;
    QTimer m_styleSave;
    QTimer m_songRetry;
    std::optional<QString> m_wantedSongId;   // picked while a busy save kept the editor on this song
};
