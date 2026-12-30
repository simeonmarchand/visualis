#pragma once

#include "live/livestate.h"
#include "media/mediaasset.h"

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVariantAnimation>
#include <QtQml/qqmlregistration.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <QVideoSink>

class BackgroundSource;
class QJSEngine;
class QQmlEngine;
class QQuickItem;
Q_MOC_INCLUDE(<QQuickItem>)

// One of the player's two slots, as an output draws it.
struct BackgroundSlot {
    Q_GADGET
    QML_VALUE_TYPE(backgroundSlot)
    Q_PROPERTY(QString kind MEMBER kind)      // "none", "video", "image", or "color" (#399)
    Q_PROPERTY(QString color MEMBER color)    // a color's "#RRGGBB"
    Q_PROPERTY(QUrl image MEMBER image)       // a still's picture, from the "background" image provider
    Q_PROPERTY(double opacity MEMBER opacity)
    // Where it's drawn across the output, in output widths: 0 in place, 1 just off the right
    // edge. Only a push moves it (#414).
    Q_PROPERTY(double offset MEMBER offset)
    Q_PROPERTY(bool front MEMBER front)       // drawn on top: the one showing, or fading in
    // Whether the output shows all of an image or video, with bars, or crops it to fill (#420).
    Q_PROPERTY(bool fit MEMBER fit)

public:
    QString kind = QStringLiteral("none");
    QString color;
    QUrl image;
    double opacity = 0;
    double offset = 0;
    bool front = false;
    bool fit = false;
};

// Plays the live background layer (GLOSSARY.md "Background player", #98). It watches
// LiveState, resolves the layer's asset, and plays it through a video or a still source in one
// of two slots. A solid color (#399) needs no source, so it is ready immediately. Outputs only draw
// the slots, so they stay views of the live state (plan 5.2).
//
// A new background loads in the slot that isn't showing while the old one stays up, so nothing
// goes black in between, and swaps in once it has a picture. A cut swaps it in at once. The
// other kinds change it as transitionMix draws the layer's transition (#414). A cut away from a
// heard video is also a change. The picture cuts, but the sound ramps over the minimum fade so it
// doesn't click off (#525). A pick made partway through a change away from a heard video works the
// same way. The picture jumps to the end of the change, the sound keeps ramping, and the pick
// waits for the old slot (#529). The same holds when only the new video is heard: its sound ramps
// on from where it was (#537). Afterwards the player stops the old slot. A still never keeps a
// video decoder running, and two decoders run only while a change overlaps two videos (ADR 0001).
// When a background can't be shown, the old one stays up, and the player passes the failed
// background to LiveState::backgroundFailed(), so the layer reports what's showing and why.
// Clearing fades the whole layer out with the layer's transition, or cuts, and keeps it playing so
// showing it again is instant. A pick that un-clears the layer while the cleared layer's sound
// still fades out waits for that sound to fade (#537). Picking the loading background again after a
// clear keeps the cleared background hidden. Show Background brings it back (#605). A dip or push also
// clears and shows with a fade, because there is no second picture to dip to or push against, only the
// layer and black. The text layer clears with its own kind, because its clear is a change to an empty
// slide (#414).
class BackgroundPlayer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(BackgroundSlot slotA READ slotA NOTIFY slotsChanged)
    Q_PROPERTY(BackgroundSlot slotB READ slotB NOTIFY slotsChanged)
    // The layer's opacity: 0 while cleared.
    Q_PROPERTY(double opacity READ opacity NOTIFY opacityChanged)
    // How an image on the default scaling is sized to the output (#420). "fill" crops it to cover the
    // output, and "fit" shows all of it, with bars. The settings store this.
    Q_PROPERTY(QString fillMode READ fillMode WRITE setFillMode NOTIFY fillModeChanged)
    // For the operator: what's playing, and trouble playing it (a stalled video); empty when
    // fine. Why a background was refused is LiveState.backgroundAlert.
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString alert READ alert NOTIFY statusChanged)
    // The transport of the showing background (#361), in milliseconds. Only a video has a transport.
    // LiveState owns pausing through play_pause_background, and `paused` is the layer's flag: what
    // the play/pause button changes, even while the layer's next video is still loading.
    Q_PROPERTY(bool hasTransport READ hasTransport NOTIFY transportChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY transportChanged)
    Q_PROPERTY(qint64 duration READ duration NOTIFY transportChanged)
    Q_PROPERTY(qint64 position READ position NOTIFY positionChanged)
    // Position and duration as text, for example "0:05 / 0:30". Empty when there is no transport.
    Q_PROPERTY(QString timeText READ timeText NOTIFY positionChanged)
    // The time left in the video on screen, for the stage (#563), for example "1:42". Empty unless
    // the video plays once, because a looping video has no end.
    Q_PROPERTY(QString timeLeft READ timeLeft NOTIFY timeLeftChanged)
    // The background on screen, in LiveState.backgroundId's format. The loop button reads it (#495).
    Q_PROPERTY(QString showingId READ showingId NOTIFY transportChanged)
    // Whether the video on screen is muted (#506). LiveState owns muting through mute_background. A
    // video that loops is muted until the operator unmutes it, and one that plays once is heard.
    Q_PROPERTY(bool muted READ muted NOTIFY mutedChanged)
    // How loud a heard video plays, from 0 to 1 on a perceptual, logarithmic scale, as a volume
    // slider shows it. The settings save it.
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY volumeChanged)

public:
    using SourceFactory = std::function<std::unique_ptr<BackgroundSource>(visualis::MediaAsset::Kind)>;

    // Resolves assets with live->checkMedia(). `makeSource` is called four times here: a video
    // and a still for each slot. The app's makes VideoSource and StillSource.
    BackgroundPlayer(visualis::LiveState *live, const SourceFactory &makeSource, QObject *parent = nullptr);
    ~BackgroundPlayer() override;
    // Also registers the "background" image provider the slots' images come from.
    static BackgroundPlayer *create(QQmlEngine *qml, QJSEngine *);

    // Adds a view that draws the slots, and its two video sinks, one per slot. A sink that's destroyed
    // is removed automatically.
    Q_INVOKABLE void addOutput(QQuickItem *view, QVideoSink *slotA, QVideoSink *slotB);
    // Takes them out again before they're destroyed, as VideoEngine::removeTarget says.
    Q_INVOKABLE void removeOutput(QVideoSink *slotA, QVideoSink *slotB);

    BackgroundSlot slotA() const { return slot(0); }
    BackgroundSlot slotB() const { return slot(1); }
    double opacity() const { return m_opacity; }
    QString fillMode() const { return m_fillMode; }
    void setFillMode(const QString &mode);
    QString status() const;
    QString alert() const;

    bool hasTransport() const;
    bool paused() const;
    qint64 position() const;
    qint64 duration() const;
    QString timeText() const;
    QString timeLeft() const { return m_timeLeft; }
    // Scrubs the showing background. Does nothing for a still or when no background is showing.
    Q_INVOKABLE void seek(qint64 ms);
    // Whether the video on screen played once to its end and holds its last frame. False for a still.
    bool hasEnded() const;
    // Whether the front background is drawn yet. In the first half of a dip it isn't. slotsChanged()
    // announces a change.
    bool frontOnScreen() const;
    // The background on screen: an asset id without braces or a color "#RRGGBB" (#399). Empty when
    // no background is on screen.
    QString showingId() const;
    // Called when the asset's end action changes in the media library. The new end action applies
    // at once to the asset's video, on screen or loading, without a reload.
    void setAtEnd(const QUuid &asset, visualis::MediaAsset::AtEnd atEnd);
    // Called when the asset's scaling changes in the media library (#420). The change applies at once,
    // without a reload, to an asset that is on screen, loading or waiting to load.
    void setScaling(const QUuid &asset, visualis::MediaAsset::Scaling scaling);
    // Whether the output would show all of a file with this scaling and kind, with bars. Both are
    // named as in MediaLibrary.asset(). Previews call this for a file that isn't live. A binding that
    // calls it must also read fillMode, so that it re-evaluates when the setting changes.
    Q_INVOKABLE bool fitsAsset(const QString &scaling, const QString &kind) const;
    bool muted() const;
    double volume() const { return m_volume; }
    void setVolume(double volume);

    // The performance statistics (#425) ask these about a view inside `picture`. They ask again after
    // motionChanged().
    // Returns the sink of the video that plays there on screen, or null.
    QVideoSink *movingVideoIn(const QQuickItem *picture) const;
    // Returns whether a fade, dip or push draws there, or the layer fades in or out.
    bool animatesIn(const QQuickItem *picture) const;

    // Why the asset's file mustn't be deleted now (it's showing, cleared, or loading), for
    // the operator; empty when it may be.
    QString whyInUse(const QUuid &asset) const;
    // Sets where status() and a failed load look up whether an asset's file is in iCloud (#631). The app
    // passes the media library's snapshot, so this never accesses the disk. Picking such a file still
    // waits for its download, up to the load timeout.
    void setDownloadState(std::function<visualis::MediaStatus(const QUuid &asset)> state) { m_downloadState = std::move(state); }
    // How long a background may take to get its first picture before it's given up. For tests.
    void setLoadTimeout(int ms);

    // For the image provider: slot n's still.
    QImage image(int n) const;
    // For tests.
    int frontSlot() const { return m_front; }
    visualis::BackgroundRef showing() const;
    // A change between backgrounds is in progress: a fade, dip or push, or the sound of a cut away
    // from a heard video ramping (#525).
    bool changing() const { return m_change.state() == QAbstractAnimation::Running; }

signals:
    void slotsChanged();
    void opacityChanged();
    // A view was added or removed, or a change or a clear started or ended. movingVideoIn() also
    // depends on slotsChanged(), opacityChanged() and transportChanged().
    void motionChanged();
    void fillModeChanged();
    void statusChanged();
    void transportChanged();
    void positionChanged();
    // The video on screen, set to play once, reached its end. LiveState has already paused the layer.
    // Not emitted when the operator had paused it just before.
    void videoEnded(const QUuid &asset);
    // `asset` couldn't be shown, and LiveState has set the layer back to what is on screen (#574).
    void loadFailed(const QUuid &asset, const QString &why);
    // Emitted only when the text changes, so at most once per second while the video plays.
    void timeLeftChanged();
    void mutedChanged();
    void volumeChanged();

private:
    struct Slot;
    struct Pending {
        visualis::BackgroundRef background;
        visualis::Transition own;     // the layer's, which a failed pick hands back
        visualis::Transition drawn;   // the one it changes with: the operator's when set (#414)
        visualis::MediaCheck check;   // the asset's file, looked up when it was picked
        // Waiting for the back slot, where the old video's sound is ramping out (#529), or for the
        // cleared layer's sound to fade out (#537). Then loading the pick into the back slot.
        enum class Stage { Waiting, Loading } stage;
        bool afterClear = false;   // holdClear()
    };

    void layerChanged();
    // Applies the layer's clear state to its opacity and sound. `replacesFront` is true when a pick put
    // a different background in the layer than the one in front. If that pick un-clears the layer, this
    // function hides the cleared background first. `replacesFront` is false for a Show while the pick
    // loads, because that Show brings back the front background.
    void applyClear(const visualis::BackgroundLayer &layer, const visualis::Transition &drawn, bool replacesFront);
    void hideFront();
    void showFront();   // if it was hidden, and no change is drawing it
    // A pick that un-clears the layer while the cleared layer's sound still fades out holds the
    // layer cleared until that sound reaches silence, so the sound never stops at once (#537). The
    // layer's picture hides at once, the sound finishes its fade within the minimum fade, and the
    // pick waits (Pending::afterClear). A later pick that replaces the waiting pick gets a fresh
    // decision. A call that drops the waiting pick ends the hold.
    void holdClear();
    bool holdingClear() const { return m_pending && m_pending->afterClear; }
    // Called once the held sound is silent. Ends any change, applies the layer's clear as it is
    // now, and loads the waiting pick.
    void releaseClear();
    void play(const visualis::BackgroundRef &background, const visualis::Transition &own,
              const visualis::Transition &drawn, bool afterClear);
    // Slot n's source became ready or failed; ignored unless it's the one loading.
    void sourceReady(int n, BackgroundSource *source);
    void sourceFailed(int n, BackgroundSource *source, const QString &why);
    // Hands `asset` back to LiveState as one that can't show.
    void refuse(const QUuid &asset, const QString &why);
    visualis::MediaStatus pendingDownloadState() const;   // of the background that is loading
    // The loading background failed: drop it and refuse it.
    void giveUp(const QString &why);
    // Loads m_pending into the back slot, or swaps it in when there's nothing to load.
    void loadPending();
    bool loading() const { return m_pending && m_pending->stage == Pending::Stage::Loading; }
    // Loads the waiting pick once nothing holds the back slot or the layer's sound.
    void loadWaitingPick();
    void swapIn();
    // Draws the slots `progress` (0 to 1) through the change to the front slot (transitionMix).
    void drawChange(double progress);
    // Drops the background coming in while it hasn't shown yet (the first half of a dip), so a new
    // pick never flashes it. The old one stays in front as faded as it is, and the next change
    // starts from there, as the text does (#414).
    void dropUnseenChange();
    // Ends a change in progress so a new pick can start. If the incoming background isn't visible
    // yet, dropUnseenChange drops it. If the old background is a heard video, or the new one is a
    // video that can be heard (audible(), since a push shows it in full before its sound rises),
    // rampChange ends the change, and the pick waits for the old slot.
    // Otherwise finishChange ends the change at once.
    void endChangeForPick();
    // Jumps the picture of a change in progress to the end at once. The sound ramps the rest of the way
    // over the minimum fade, or the time the change had left, if that's shorter, as on a cut (#525,
    // #529, #537), so neither video's sound jumps.
    void rampChange();
    // Ends a change in progress at once. endChange() ends a change that runs its full length.
    void finishChange();
    void endChange();
    void cancelPending();
    // If a change stops early, a pick waiting for its end would never load. Every caller that stops
    // a change early is about to replace the pick, so this drops the pick.
    void dropWaitingPick();
    // Stops slot n's sources and empties it.
    void retire(int n);
    BackgroundSlot slot(int n) const;
    bool stillsFit() const { return m_fillMode == QLatin1String("fit"); }
    // True when slot n plays `source` and slot n is on screen.
    bool isShowing(int n, const BackgroundSource *source) const;
    // Returns the front slot's video source, or null if it has none.
    BackgroundSource *transport() const;
    void updateTimeLeft();
    // Records the live layer in the front slot if that slot shows the layer's background. Then pauses
    // or plays the front video to match the layer.
    void takeLayer();
    // Sets each slot's video volume (#506).
    void applyAudio();
    // Returns slot n's share of the layer's sound, from 0 to 1, before mute and volume apply.
    double share(int n) const;
    // Returns whether slot n's video can be heard now.
    bool heard(int n) const;
    // Returns whether slot n's video would be heard if its share were above 0.
    bool audible(int n) const;
    // Tells LiveState what's on screen and whether it loops, for mute_background (#506).
    void reportShowing();
    Slot &back() { return *m_slots[1 - m_front]; }

    QPointer<visualis::LiveState> m_live;
    std::array<std::unique_ptr<Slot>, 2> m_slots;
    // These are the values that addOutput() received.
    struct Output {
        QPointer<QQuickItem> view;
        std::array<QPointer<QVideoSink>, 2> sinks;
    };
    const Output *outputIn(const QQuickItem *picture) const;
    std::vector<Output> m_outputs;
    std::function<visualis::MediaStatus(const QUuid &asset)> m_downloadState =
        [](const QUuid &) { return visualis::MediaStatus::Ok; };
    int m_front = 0;
    visualis::BackgroundRef m_wanted;   // the layer's background last seen
    bool m_cleared = false;
    bool m_paused = false;   // the layer's, last seen
    int m_clears = 0;   // LiveState::history's count at the last layerChanged()
    bool m_frontCleared = false;   // the cleared state that goes with what's showing
    std::optional<Pending> m_pending;   // waiting for the back slot, or loading in it
    QTimer m_loadTimer;
    QVariantAnimation m_change;         // the front slot coming in, 0 to 1
    visualis::TransitionKind m_changeKind = visualis::TransitionKind::Cut;   // what m_change draws
    // The old slot's opacity when the change began, or 0 if the layer was cleared. In a pick's
    // sound ramp, it scales the old slot's sound share (rampChange).
    double m_outFrom = 1;
    QVariantAnimation m_clearFade;      // the layer's opacity
    double m_opacity = 1;
    // The layer's sound (#506). It is 1 when the video may be heard, and 0 while the layer is
    // cleared or covered.
    bool m_audible = true;
    double m_sound = 1;
    QVariantAnimation m_soundFade;
    QString m_timeLeft;
    bool m_mutedShown = true;   // muted(), last emitted
    double m_volume = 1;
    QString m_fillMode;
};
