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

#include <QVideoSink>

class BackgroundSource;
class QJSEngine;
class QQmlEngine;

// One of the player's two slots, as an output draws it.
struct BackgroundSlot {
    Q_GADGET
    QML_VALUE_TYPE(backgroundSlot)
    Q_PROPERTY(QString kind MEMBER kind)      // "none", "video", or "image"
    Q_PROPERTY(QUrl image MEMBER image)       // a still's picture, from the "background" image provider
    Q_PROPERTY(double opacity MEMBER opacity)
    // Where it's drawn across the output, in output widths: 0 in place, 1 just off the right
    // edge. Only a push moves it (#414).
    Q_PROPERTY(double offset MEMBER offset)
    Q_PROPERTY(bool front MEMBER front)       // drawn on top: the one showing, or fading in

public:
    QString kind = QStringLiteral("none");
    QUrl image;
    double opacity = 0;
    double offset = 0;
    bool front = false;
};

// Plays the live background layer (GLOSSARY.md "Background player", #98). It watches
// LiveState, resolves the layer's asset, and plays it through a video or a still source in one
// of two slots. Outputs only draw the slots, so they stay views of the live state (plan 5.2).
//
// A new background loads in the slot that isn't showing while the old one stays up, so nothing
// goes black in between, and swaps in once it has a picture. A cut swaps it in at once, but a
// heard video it cuts away from plays on unseen while its sound ramps out (#525). The other kinds
// change it as transitionMix draws the layer's transition (#414). Afterwards the player stops the
// old slot, so a still never keeps a video decoder running, and two decoders run only while a
// change or a ramp overlaps two videos (ADR 0001). A background that can't be
// shown leaves the old one up, and the player passes it to LiveState::backgroundFailed(), so the
// layer reports what's showing and why.
// Clearing fades the whole layer out with the layer's transition, or cuts, and keeps it playing so
// showing it again is instant. A dip or push also clears and shows with a fade, because there is
// no second picture to dip to or push against, only the layer and black. The text layer clears
// with its own kind, because its clear is a change to an empty slide (#414).
class BackgroundPlayer : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(BackgroundSlot slotA READ slotA NOTIFY slotsChanged)
    Q_PROPERTY(BackgroundSlot slotB READ slotB NOTIFY slotsChanged)
    // The layer's opacity: 0 while cleared.
    Q_PROPERTY(double opacity READ opacity NOTIFY opacityChanged)
    // How stills meet the output's shape: "fill" (cropped to cover it) or "fit" (whole, with
    // bars). Saved in the settings.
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
    // The asset of the background on screen, read by the loop button (#495).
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

    // An output's two video sinks, one per slot. Sinks that are destroyed drop out on their own.
    Q_INVOKABLE void addOutput(QVideoSink *slotA, QVideoSink *slotB);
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
    // Scrubs the showing background. Does nothing for a still or when no background is showing.
    Q_INVOKABLE void seek(qint64 ms);
    // The asset id of the background on screen, without braces. Empty when no background is on
    // screen.
    QString showingId() const;
    // Called when the asset's end action changes in the media library. The new end action applies
    // at once to the asset's video, on screen or loading, without a reload.
    void setAtEnd(const QUuid &asset, visualis::MediaAsset::AtEnd atEnd);
    bool muted() const;
    double volume() const { return m_volume; }
    void setVolume(double volume);

    // Why the asset's file mustn't be deleted now (it's showing, cleared, or loading), for
    // the operator; empty when it may be.
    QString whyInUse(const QUuid &asset) const;
    // How long a background may take to get its first picture before it's given up. For tests.
    void setLoadTimeout(int ms);

    // For the image provider: slot n's still.
    QImage image(int n) const;
    // For tests.
    int frontSlot() const { return m_front; }
    QUuid showing() const;
    // A fade, dip or push between backgrounds is in progress.
    bool changing() const { return m_change.state() == QAbstractAnimation::Running; }

signals:
    void slotsChanged();
    void opacityChanged();
    void fillModeChanged();
    void statusChanged();
    void transportChanged();
    void positionChanged();
    void mutedChanged();
    void volumeChanged();

private:
    struct Slot;
    struct Pending {
        QUuid asset;
        visualis::Transition own;     // the layer's, which a failed pick hands back
        visualis::Transition drawn;   // the one it changes with: the operator's when set (#414)
    };

    void layerChanged();
    void play(const QUuid &asset, const visualis::Transition &own, const visualis::Transition &drawn);
    // Slot n's source became ready or failed; ignored unless it's the one loading.
    void sourceReady(int n, BackgroundSource *source);
    void sourceFailed(int n, BackgroundSource *source, const QString &why);
    // Hands `asset` back to LiveState as one that can't show.
    void refuse(const QUuid &asset, const QString &why);
    // The loading background failed: drop it and refuse it.
    void giveUp(const QString &why);
    void swapIn();
    // Draws the slots `progress` (0 to 1) through the change to the front slot (transitionMix).
    void drawChange(double progress);
    // Drops the background coming in while it hasn't shown yet (the first half of a dip), so a new
    // pick never flashes it. The old one stays in front as faded as it is, and the next change
    // starts from there, as the text does (#414).
    void dropUnseenChange();
    // Ends a change in progress at once. endChange() ends a change that runs its full length.
    void finishChange();
    void endChange();
    void cancelPending();
    // Stops slot n's sources and empties it.
    void retire(int n);
    // Takes slot n off screen at once after a cut. A heard video keeps playing unseen while its
    // sound ramps out, so it doesn't click off (#525); anything else is retired at once.
    void cutAway(int n);
    BackgroundSlot slot(int n) const;
    // True when slot n plays `source` and slot n is on screen.
    bool isShowing(int n, const BackgroundSource *source) const;
    // Returns the front slot's video source, or null if it has none.
    BackgroundSource *transport() const;
    // Pauses or plays the front video to match the layer's paused state, if the video belongs to
    // the layer.
    void applyPaused();
    // Gives the front video the layer's mute, and sets each slot's video volume (#506).
    void applyAudio();
    // Tells LiveState what's on screen and whether it loops, for mute_background (#506).
    void reportShowing();
    Slot &back() { return *m_slots[1 - m_front]; }

    QPointer<visualis::LiveState> m_live;
    std::array<std::unique_ptr<Slot>, 2> m_slots;
    int m_front = 0;
    QUuid m_wanted;   // the layer's asset last seen
    bool m_cleared = false;
    bool m_paused = false;   // the layer's, last seen
    bool m_frontCleared = false;   // the cleared state that goes with what's showing
    std::optional<Pending> m_pending;   // loading in the back slot
    QTimer m_loadTimer;
    QVariantAnimation m_change;         // the front slot coming in, 0 to 1
    visualis::TransitionKind m_changeKind = visualis::TransitionKind::Cut;   // what m_change draws
    double m_outFrom = 1;               // the old slot's opacity when the change began: 0 if cleared
    QVariantAnimation m_clearFade;      // the layer's opacity
    double m_opacity = 1;
    // The layer's sound (#506). It is 1 when the video may be heard, and 0 while the layer is
    // cleared or covered.
    bool m_audible = true;
    double m_sound = 1;
    QVariantAnimation m_soundFade;
    // The slot a cut took off screen while its video's sound ramps out (#525), or -1, and that
    // video's share of the sound, ramping from where it was to 0.
    int m_cutAway = -1;
    double m_cutAwaySound = 0;
    QVariantAnimation m_cutAwayFade;
    bool m_mutedShown = true;   // muted(), last emitted
    double m_volume = 1;
    QString m_fillMode;
};
