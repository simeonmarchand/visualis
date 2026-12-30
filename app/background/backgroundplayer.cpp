#include "background/backgroundplayer.h"

#include "background/backgroundsource.h"
#include "library/medialibrary.h"
#include "live/stagetimer.h"

#include <QtAudio>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QSettings>

#include <algorithm>
#include <utility>

using namespace visualis;

struct BackgroundPlayer::Slot {
    std::unique_ptr<BackgroundSource> video;
    std::unique_ptr<BackgroundSource> still;
    // The live layer as it was while this slot showed it. A failed pick puts this layer back. Its
    // background is null when the slot is empty.
    BackgroundLayer layer;
    MediaAsset::Kind kind = MediaAsset::Kind::Image;   // an asset's
    MediaAsset::Scaling scaling = MediaAsset::Scaling::Default;   // an asset's (#420)
    double opacity = 0;
    double offset = 0;              // BackgroundSlot::offset
    quint64 imageGeneration = 0;   // so each new still is a new URL, which QML loads afresh
    bool playsOnce = false;

    bool muted() const { return layer.muted.value_or(!playsOnce); }
    void setPlaysOnce(bool once)
    {
        playsOnce = once;
        video->setPlayOnce(once);
    }

    // The source that plays its asset, or null when it's empty or holds a color. A color needs no source.
    BackgroundSource *source() const
    {
        if (layer.background.mediaAsset().isNull())
            return nullptr;
        return kind == MediaAsset::Kind::Video ? video.get() : still.get();
    }
};

namespace {

const QString kFillModeKey = QStringLiteral("background/fillMode");
const QString kVolumeKey = QStringLiteral("background/volume");
// The minimum fade_background duration, used when the layer's transition is 0 ms.
constexpr int kMinFadeMs = 300;

// Serves each slot's still to the outputs' Image items: "image://background/<slot>/<n>". The
// image is decoded already (StillSource), so a request only hands it over.
class BackgroundImages : public QQuickImageProvider
{
public:
    explicit BackgroundImages(BackgroundPlayer *player)
        : QQuickImageProvider(QQuickImageProvider::Image)
        , m_player(player)
    {
    }

    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        const QImage image = m_player ? m_player->image(id.section('/', 0, 0).toInt()) : QImage();
        if (size)
            *size = image.size();
        return image;
    }

private:
    QPointer<BackgroundPlayer> m_player;
};

} // namespace

BackgroundPlayer::BackgroundPlayer(LiveState *live, const SourceFactory &makeSource, QObject *parent)
    : QObject(parent)
    , m_live(live)
    , m_fillMode(QStringLiteral("fill"))
{
    for (int n = 0; n < 2; ++n) {
        auto slot = std::make_unique<Slot>();
        slot->video = makeSource(MediaAsset::Kind::Video);
        slot->still = makeSource(MediaAsset::Kind::Image);
        for (BackgroundSource *source : {slot->video.get(), slot->still.get()}) {
            connect(source, &BackgroundSource::ready, this, [this, n, source] { sourceReady(n, source); });
            connect(source, &BackgroundSource::failed, this,
                    [this, n, source](const QString &why) { sourceFailed(n, source, why); });
            connect(source, &BackgroundSource::statusChanged, this, &BackgroundPlayer::statusChanged);
            connect(source, &BackgroundSource::transportChanged, this, [this, n, source] {
                if (isShowing(n, source))
                    emit transportChanged();
            });
            connect(source, &BackgroundSource::positionChanged, this, [this, n, source] {
                if (isShowing(n, source))
                    emit positionChanged();
            });
            // LiveState does nothing when a video ends after the layer has moved to another
            // background.
            connect(source, &BackgroundSource::ended, this, [this, n, source] {
                if (!m_live || !isShowing(n, source))
                    return;
                const QUuid asset = m_slots[n]->layer.background.mediaAsset();
                // The end can be reported just after the operator paused the video. It stays then.
                const BackgroundLayer &layer = m_live->storedBackground();
                const bool stopped = layer.background.mediaAsset() == asset && layer.paused;
                m_live->backgroundEnded(asset);
                if (!stopped)
                    emit videoEnded(asset);
            });
        }
        m_slots[n] = std::move(slot);
    }
    for (auto signal : {&BackgroundPlayer::slotsChanged, &BackgroundPlayer::transportChanged,
                        &BackgroundPlayer::positionChanged})
        connect(this, signal, this, &BackgroundPlayer::updateTimeLeft);
    m_change.setEndValue(1.0);
    connect(&m_change, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        // Setting the start or the duration of a stopped change emits too. Each caller draws the
        // change itself before it starts, and the audio must not jump to the stopped state between.
        if (!changing())
            return;
        drawChange(value.toDouble());
        applyAudio();
        emit slotsChanged();
    });
    connect(&m_change, &QVariantAnimation::finished, this, [this] {
        endChange();
        loadWaitingPick();
    });
    connect(&m_clearFade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_opacity = value.toDouble();
        emit opacityChanged();
    });
    for (const QVariantAnimation *a : {&m_change, &m_clearFade})
        connect(a, &QVariantAnimation::stateChanged, this, &BackgroundPlayer::motionChanged);
    connect(&m_soundFade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        // Setting the start or end of the stopped fade emits the last fade's end value (#529).
        if (m_soundFade.state() != QAbstractAnimation::Running)
            return;
        m_sound = value.toDouble();
        applyAudio();
    });
    connect(&m_soundFade, &QVariantAnimation::finished, this, [this] {
        if (holdingClear())
            releaseClear();
    });

    // A video that never plays (or a still that never decodes) would leave the layer saying
    // one thing and the outputs another, so a load that takes this long is given up.
    m_loadTimer.setSingleShot(true);
    m_loadTimer.setInterval(10'000);
    connect(&m_loadTimer, &QTimer::timeout, this, [this] {
        if (loading())
            giveUp(QStringLiteral("it didn't start within %1 s").arg(m_loadTimer.interval() / 1000.0));
    });

    if (!m_live)
        return;
    connect(m_live, &LiveState::changed, this, &BackgroundPlayer::layerChanged);
    // Whatever is live already shows, without a fade in: as an output window that opens.
    m_cleared = m_live->background().cleared;
    m_opacity = m_cleared ? 0 : 1;
    m_audible = !m_cleared && m_live->cover() == LiveState::Cover::None;
    m_sound = m_audible ? 1 : 0;
    layerChanged();
}

BackgroundPlayer::~BackgroundPlayer()
{
    // An animation that's destroyed while it runs still reports that it stopped. Its listeners would
    // then read members that are already destroyed.
    m_change.disconnect(this);
    m_clearFade.disconnect(this);
}

BackgroundPlayer *BackgroundPlayer::create(QQmlEngine *qml, QJSEngine *)
{
    auto *live = qml->singletonInstance<LiveState *>("Visualis.Ui", "LiveState");
    auto *player = new BackgroundPlayer(live, [](MediaAsset::Kind kind) -> std::unique_ptr<BackgroundSource> {
        if (kind == MediaAsset::Kind::Video)
            return std::make_unique<VideoSource>();
        return std::make_unique<StillSource>();
    });
    player->setFillMode(QSettings().value(kFillModeKey, player->fillMode()).toString());
    connect(player, &BackgroundPlayer::fillModeChanged, player,
            [player] { QSettings().setValue(kFillModeKey, player->fillMode()); });
    player->setVolume(QSettings().value(kVolumeKey, player->volume()).toDouble());
    connect(player, &BackgroundPlayer::volumeChanged, player,
            [player] { QSettings().setValue(kVolumeKey, player->volume()); });
    qml->addImageProvider(QStringLiteral("background"), new BackgroundImages(player));
    if (auto *media = qml->singletonInstance<MediaLibrary *>("Visualis.Ui", "MediaLibrary")) {
        media->addInUse([player = QPointer(player)](const QUuid &asset) {
            const QString why = player ? player->whyInUse(asset) : QString();
            return why.isEmpty() ? why : why + QStringLiteral(". Pick another background before deleting it.");
        });
        player->setDownloadState([media = QPointer(media)](const QUuid &asset) {
            return media ? media->snapshot().downloadState(asset) : MediaStatus::Ok;
        });
        connect(media, &MediaLibrary::inCloudChanged, player, &BackgroundPlayer::statusChanged);
        connect(media, &MediaLibrary::atEndChanged, player, &BackgroundPlayer::setAtEnd);
        connect(media, &MediaLibrary::scalingChanged, player, &BackgroundPlayer::setScaling);
    }
    return player;
}

void BackgroundPlayer::addOutput(QQuickItem *view, QVideoSink *slotA, QVideoSink *slotB)
{
    m_slots[0]->video->addTarget(slotA);
    m_slots[1]->video->addTarget(slotB);
    std::erase_if(m_outputs, [](const Output &o) { return !o.sinks[0] && !o.sinks[1]; });
    m_outputs.push_back({view, {slotA, slotB}});
    emit motionChanged();
}

void BackgroundPlayer::removeOutput(QVideoSink *slotA, QVideoSink *slotB)
{
    m_slots[0]->video->removeTarget(slotA);
    m_slots[1]->video->removeTarget(slotB);
    std::erase_if(m_outputs, [=](const Output &o) { return o.sinks[0] == slotA && o.sinks[1] == slotB; });
    emit motionChanged();
}

const BackgroundPlayer::Output *BackgroundPlayer::outputIn(const QQuickItem *picture) const
{
    const auto it = std::find_if(m_outputs.cbegin(), m_outputs.cend(), [picture](const Output &o) {
        return o.view && o.view->isVisible() && picture->isAncestorOf(o.view);
    });
    return it == m_outputs.cend() ? nullptr : &*it;
}

QVideoSink *BackgroundPlayer::movingVideoIn(const QQuickItem *picture) const
{
    const BackgroundSource *t = transport();
    if (!t || t->paused() || m_opacity == 0 || m_slots[m_front]->opacity == 0)
        return nullptr;
    const Output *output = outputIn(picture);
    return output ? output->sinks[m_front].data() : nullptr;
}

bool BackgroundPlayer::animatesIn(const QQuickItem *picture) const
{
    // A cut can also run as a change, but only its sound ramps (#525).
    const bool animates = (changing() && m_changeKind != TransitionKind::Cut)
                          || m_clearFade.state() == QAbstractAnimation::Running;
    return animates && outputIn(picture);
}

void BackgroundPlayer::setFillMode(const QString &mode)
{
    const QString valid = mode == QLatin1String("fit") ? mode : QStringLiteral("fill");
    if (valid == m_fillMode)
        return;
    m_fillMode = valid;
    emit fillModeChanged();
    emit slotsChanged();
}

void BackgroundPlayer::layerChanged()
{
    // The layer as stored, so a failed pick hands back its own transition, and the transition
    // to draw changes with, which is the operator's when set (#414).
    const BackgroundLayer &layer = m_live->storedBackground();
    const Transition drawn = m_live->background().transition;
    const bool newBackground = layer.background != m_wanted;
    // The operator cleared the layer, then picked its background again (#605). While that background is
    // pending, this un-clears the layer as a new pick does. During a hold the layer stays cleared until
    // the hold ends.
    const bool pickUnclears = !newBackground && m_cleared && !layer.cleared && !layer.shownAgain;
    const bool pickedAgain = pickUnclears && m_pending && !holdingClear();
    const bool picked = newBackground || pickedAgain;
    // A macro can pick, clear and show in one go. The Show came last, so the front one shows meanwhile.
    const bool replacesFront = picked && !layer.shownAgain
                               && layer.background != m_slots[m_front]->layer.background;
    const bool startsHold = replacesFront && m_cleared && !layer.cleared && (heard(0) || heard(1));
    // A pick makes a new decision. Any other call leaves a hold as it is.
    const bool hold = picked ? startsHold : holdingClear();
    if (newBackground && !m_pending)
        m_frontCleared = m_cleared;   // what comes back if this pick fails
    // A macro can clear the background and pick another, in either order, before this runs. The one on
    // screen then stays cleared if the pick fails, unless the macro then showed the background again.
    const int clears = m_live->history().background;
    if (std::exchange(m_clears, clears) != clears && (newBackground || m_pending))
        m_frontCleared = !layer.shownAgain;
    // The layer's background was still changing in while the layer was cleared, and is picked again (#605).
    // The old one mustn't show through now, so the picture jumps to the end. A heard video's sound ramps.
    if (pickUnclears && !m_pending && changing()) {
        if (audible(m_front) || heard(1 - m_front))
            rampChange();
        else
            finishChange();
    }
    if (startsHold && !holdingClear())
        holdClear();
    if (!hold) {
        applyClear(layer, drawn, replacesFront);
        if (layer.shownAgain)
            showFront();   // a macro cleared and showed, which leaves m_cleared as it was
    }
    // Every slide change calls this. Only a pick changes anything.
    if (picked) {
        m_wanted = layer.background;
        play(layer.background, layer.transition, drawn, hold);
    }
    if (!m_pending)
        m_frontCleared = m_cleared;
    takeLayer();
    applyAudio();
    if (layer.paused != m_paused) {
        m_paused = layer.paused;
        emit transportChanged();
    }
    updateTimeLeft();   // the layer may have been cleared or shown
}

void BackgroundPlayer::applyClear(const BackgroundLayer &layer, const Transition &drawn, bool replacesFront)
{
    int soundMs = kMinFadeMs;
    // A new background un-clears the layer; the cleared one mustn't show while it loads. A change
    // under way ends first, unseen since the layer is cleared, so the cleared background stays the
    // one in front and the one it was replacing can't come back.
    if (m_cleared && !layer.cleared && replacesFront) {
        finishChange();
        hideFront();
    }
    if (layer.cleared != m_cleared) {
        m_cleared = layer.cleared;
        // Clear or Show, not a pick that un-clears the layer: it's for the one on screen too, so a
        // pick still loading that fails puts that one back as the operator left the layer.
        if (!replacesFront)
            m_frontCleared = m_cleared;
        // Shown again after a failed pick over it was put back cleared: it was left hidden.
        if (!m_cleared && !replacesFront)
            showFront();
        const double target = m_cleared ? 0 : 1;
        m_clearFade.stop();
        // fade_background fades even when the layer's transition is a cut, so the fade never takes 0 ms.
        const int ms = layer.forceFade ? std::max(drawn.ms, kMinFadeMs) : drawn.ms;
        // A dip or a push clears and shows the whole layer with a fade.
        if ((layer.forceFade || drawn.kind != TransitionKind::Cut) && ms > 0) {
            m_clearFade.setStartValue(m_opacity);
            m_clearFade.setEndValue(target);
            m_clearFade.setDuration(ms);
            m_clearFade.start();
            soundMs = ms;
        } else {
            m_opacity = target;
            emit opacityChanged();
        }
    }
    // The sound fades with a clear that fades. A cut clear, black, and the logo all cut the picture
    // at once, but the sound still fades out quickly so it doesn't click off.
    if (const bool audible = !m_cleared && m_live->cover() == LiveState::Cover::None; audible != m_audible) {
        m_audible = audible;
        m_soundFade.stop();
        m_soundFade.setStartValue(m_sound);
        m_soundFade.setEndValue(audible ? 1.0 : 0.0);
        m_soundFade.setDuration(soundMs);
        m_soundFade.start();
    }
}

void BackgroundPlayer::hideFront()
{
    if (m_slots[m_front]->opacity > 0) {
        m_slots[m_front]->opacity = 0;
        emit slotsChanged();
    }
}

void BackgroundPlayer::showFront()
{
    Slot &front = *m_slots[m_front];
    if (!front.layer.background.isNull() && front.opacity == 0 && !changing()) {
        front.opacity = 1;
        emit slotsChanged();
    }
}

void BackgroundPlayer::holdClear()
{
    m_clearFade.stop();
    m_opacity = 0;
    emit opacityChanged();
    // Something is heard, so the cleared layer's sound is still fading to 0. It finishes over the
    // minimum fade, or sooner if the clear's fade had less time left.
    const int left = m_soundFade.duration() - m_soundFade.currentTime();
    m_soundFade.stop();
    m_soundFade.setStartValue(m_sound);
    m_soundFade.setEndValue(0.0);
    m_soundFade.setDuration(std::clamp(left, 1, kMinFadeMs));
    m_soundFade.start();
}

void BackgroundPlayer::releaseClear()
{
    m_pending->afterClear = false;
    // The layer is silent now, so a change still under way can end at once. This doesn't call
    // finishChange(), because finishChange() drops the waiting pick.
    if (changing()) {
        m_change.stop();
        endChange();
    }
    // The cleared background stays hidden, even if the operator cleared the layer again meanwhile. Only a
    // Show brings it back (#605).
    const BackgroundLayer &layer = m_live->storedBackground();
    if (!layer.shownAgain)
        hideFront();
    applyClear(layer, m_live->background().transition, !layer.shownAgain);
    takeLayer();
    applyAudio();
    loadWaitingPick();
}

void BackgroundPlayer::play(const BackgroundRef &background, const Transition &own, const Transition &drawn,
                            bool afterClear)
{
    // The same background was picked again (#605). Its load continues, unless it must wait for the
    // cleared layer's sound.
    if (!afterClear && loading() && m_pending->background == background)
        return;
    // While the layer is cleared, a change under way goes on unseen, so the cleared background
    // stays the one in front.
    if (!m_cleared)
        endChangeForPick();
    cancelPending();
    if (background == m_slots[m_front]->layer.background) {   // back to what's showing
        // Hidden for a pick that failed, or partway out when a dip was dropped; it stays hidden if
        // the layer went back to cleared.
        if (m_slots[m_front]->opacity < 1 && !background.isNull() && !m_cleared) {
            m_slots[m_front]->opacity = 1;
            emit slotsChanged();
        }
        emit statusChanged();
        return;
    }
    const QUuid asset = background.mediaAsset();
    MediaCheck check;
    if (!asset.isNull()) {
        // LiveState checked the asset just before this call. This looks up the file, which may have
        // been removed since.
        check = m_live->checkMedia(asset);
        if (!check.ok() || check.path.isEmpty()) {
            refuse(asset, check.message.isEmpty() ? QStringLiteral("The background's file can't be found.")
                                                  : check.message);
            return;
        }
    }
    m_pending = Pending{background, own, drawn, check, Pending::Stage::Waiting, afterClear};
    emit statusChanged();
    loadWaitingPick();
}

void BackgroundPlayer::loadWaitingPick()
{
    // The old background's sound may be ramping out in the back slot, or the cleared layer's sound
    // may be fading out.
    if (m_pending && m_pending->stage == Pending::Stage::Waiting && !changing() && !holdingClear())
        loadPending();
}

void BackgroundPlayer::loadPending()
{
    m_pending->stage = Pending::Stage::Loading;
    Slot &next = back();
    const MediaCheck check = m_pending->check;   // swapIn() and giveUp() reset m_pending
    const bool hasAsset = !m_pending->background.mediaAsset().isNull();
    if (hasAsset)
        next.kind = check.kind;
    next.scaling = check.scaling;
    next.layer = BackgroundLayer{m_pending->background, false, m_pending->own};
    next.setPlaysOnce(hasAsset && check.atEnd != MediaAsset::AtEnd::Loop);
    if (BackgroundSource *source = next.source()) {
        source->load(check.path);
        m_loadTimer.start();
        emit statusChanged();
    } else {
        swapIn();   // none, or a color: nothing to load
    }
}

void BackgroundPlayer::refuse(const QUuid &asset, const QString &why)
{
    if (!m_live)
        return;
    const BackgroundSource *t = transport();   // still the old background, paused or not
    const Slot &front = *m_slots[m_front];
    BackgroundLayer old = front.layer;
    old.cleared = m_frontCleared;
    old.forceFade = false;
    old.shownAgain = false;
    // In a playlist, a paused still stays paused. A pause pressed while the failed pick loaded also
    // stays, or the run would continue after the operator stopped it (#574).
    const bool stopped = !old.playlist.isNull() && (old.paused || m_live->storedBackground().paused);
    old.paused = (t && t->paused()) || stopped;
    m_live->backgroundFailed(asset, old, why);
    emit loadFailed(asset, why);
}

void BackgroundPlayer::giveUp(const QString &why)
{
    const QUuid asset = m_pending->background.mediaAsset();
    const MediaStatus state = m_downloadState ? m_downloadState(asset) : MediaStatus::Ok;
    const QString reason = state == MediaStatus::NotDownloaded
                               ? QStringLiteral("it's still downloading from iCloud. Try again in a moment.")
                           : isInCloud(state) ? inCloudMessage(state, m_pending->check.name)
                                              : why;
    cancelPending();
    emit statusChanged();
    refuse(asset, QStringLiteral("The background can't be shown: %1").arg(reason));
}

QString BackgroundPlayer::whyInUse(const QUuid &asset) const
{
    if (asset.isNull())
        return {};
    if (asset == showing().mediaAsset())
        return m_cleared ? QStringLiteral("it's the current background (cleared)") : QStringLiteral("it's the live background");
    if (m_pending && m_pending->background.mediaAsset() == asset)
        return QStringLiteral("it's loading as the background");
    return {};
}

void BackgroundPlayer::setLoadTimeout(int ms)
{
    m_loadTimer.setInterval(ms);
}

void BackgroundPlayer::sourceReady(int n, BackgroundSource *source)
{
    if (loading() && n != m_front && m_slots[n]->source() == source)
        swapIn();
}

void BackgroundPlayer::sourceFailed(int n, BackgroundSource *source, const QString &why)
{
    if (loading() && n != m_front && m_slots[n]->source() == source)
        giveUp(why);
}

void BackgroundPlayer::swapIn()
{
    m_loadTimer.stop();
    const Pending pending = *std::exchange(m_pending, std::nullopt);
    const Transition &transition = pending.drawn;
    const bool oldHeard = heard(m_front);
    const int old = m_front;
    m_front = 1 - m_front;
    Slot &in = *m_slots[m_front];
    // Any kind at 0 ms is a cut.
    m_changeKind = transition.ms > 0 ? transition.kind : TransitionKind::Cut;
    if (in.source() == in.still.get())
        ++in.imageGeneration;
    // The old one starts from its current state. If it was cleared, it stays hidden.
    m_outFrom = m_slots[old]->opacity;
    // A cut draws the new picture at once. When the old video is heard, the sound ramps over the
    // minimum fade so it doesn't click off (#525).
    const int ms = m_changeKind != TransitionKind::Cut ? transition.ms : oldHeard ? kMinFadeMs : 0;
    if (ms > 0) {
        drawChange(0);
        m_change.setStartValue(0.0);
        m_change.setDuration(ms);
        m_change.start();
    } else {
        drawChange(1);
        retire(old);
    }
    takeLayer();
    applyAudio();
    reportShowing();
    emit slotsChanged();
    emit statusChanged();
    emit transportChanged();
    emit positionChanged();
}

void BackgroundPlayer::drawChange(double progress)
{
    Slot &in = *m_slots[m_front];
    Slot &out = back();
    // A background covers the one beneath it; fading to no background shows black through.
    const TransitionMix mix = transitionMix(m_changeKind, progress, !in.layer.background.isNull());
    in.opacity = mix.inOpacity;
    in.offset = mix.inOffset;
    out.opacity = m_outFrom * mix.outOpacity;
    out.offset = mix.outOffset;
}

void BackgroundPlayer::dropUnseenChange()
{
    m_change.stop();
    dropWaitingPick();
    const int unseen = m_front;
    m_front = 1 - m_front;
    retire(unseen);
    takeLayer();
    applyAudio();
    reportShowing();
    emit slotsChanged();
    emit transportChanged();
    emit positionChanged();
}

void BackgroundPlayer::endChangeForPick()
{
    if (!changing())
        return;
    if (m_slots[m_front]->opacity == 0) {
        dropUnseenChange();
        return;
    }
    // The new slot counts while its share is still 0: a push draws its picture in full from the
    // first frame, before its sound has risen.
    if (!audible(m_front) && !heard(1 - m_front)) {
        finishChange();
        return;
    }
    rampChange();
}

void BackgroundPlayer::rampChange()
{
    if (m_changeKind == TransitionKind::Cut)
        return;   // already ramping
    // Each slot's sound continues from its current level. The old slot's sound falls from its
    // share, and the new slot's sound rises from its share (#537). In a cut's ramp the new slot's
    // share is the ramp's progress, and the old slot's is m_outFrom * (1 - progress). A cut draws
    // no old picture, so m_outFrom only scales the old sound.
    const double in = share(m_front);
    m_outFrom = in < 1 ? share(1 - m_front) / (1 - in) : 0;
    // The ramp takes the minimum fade, or less if the change had less time left, so the pick never
    // waits longer than the change would have run.
    const int ms = std::clamp(m_change.duration() - m_change.currentTime(), 1, kMinFadeMs);
    m_change.stop();
    m_changeKind = TransitionKind::Cut;
    drawChange(in);
    m_change.setStartValue(in);
    m_change.setDuration(ms);
    m_change.start();
    applyAudio();
    emit slotsChanged();
}

void BackgroundPlayer::finishChange()
{
    if (!changing())
        return;
    m_change.stop();
    endChange();
    dropWaitingPick();
}

void BackgroundPlayer::endChange()
{
    drawChange(1);
    retire(1 - m_front);
    applyAudio();
    emit slotsChanged();
}

void BackgroundPlayer::cancelPending()
{
    if (!m_pending)
        return;
    const bool wasLoading = loading();
    m_loadTimer.stop();
    m_pending.reset();
    if (wasLoading)
        retire(1 - m_front);
}

void BackgroundPlayer::dropWaitingPick()
{
    if (m_pending && m_pending->stage == Pending::Stage::Waiting)
        m_pending.reset();
}

void BackgroundPlayer::retire(int n)
{
    Slot &s = *m_slots[n];
    s.video->stop();
    s.still->stop();
    s.layer = {};
    s.opacity = 0;
    s.offset = 0;
}

QString BackgroundPlayer::status() const
{
    if (m_pending) {
        // Loading reads the file, so macOS downloads it even after MediaDownload's try failed.
        const bool inCloud = m_downloadState && isInCloud(m_downloadState(m_pending->background.mediaAsset()));
        return inCloud ? QStringLiteral("Downloading from iCloud") : QStringLiteral("Loading");
    }
    const Slot &front = *m_slots[m_front];
    if (front.layer.background.isColor())
        return QStringLiteral("Showing a color");
    return front.source() ? front.source()->status() : QStringLiteral("No background");
}

QString BackgroundPlayer::alert() const
{
    for (const Slot *s : {m_slots[1 - m_front].get(), m_slots[m_front].get()}) {
        if (const BackgroundSource *source = s->source(); source && !source->alert().isEmpty())
            return source->alert();
    }
    return {};
}

BackgroundSource *BackgroundPlayer::transport() const
{
    const Slot &front = *m_slots[m_front];
    return front.source() == front.video.get() ? front.video.get() : nullptr;
}

void BackgroundPlayer::takeLayer()
{
    Slot &front = *m_slots[m_front];
    if (!m_live || front.layer.background != m_live->storedBackground().background)
        return;
    front.layer = m_live->storedBackground();
    if (BackgroundSource *t = transport())
        t->setPaused(front.layer.paused);
}

bool BackgroundPlayer::hasTransport() const
{
    return transport();
}

bool BackgroundPlayer::paused() const
{
    return m_paused;
}

bool BackgroundPlayer::hasEnded() const
{
    const BackgroundSource *t = transport();
    return t && t->hasEnded();
}

qint64 BackgroundPlayer::position() const
{
    const BackgroundSource *t = transport();
    return t ? t->position() : 0;
}

qint64 BackgroundPlayer::duration() const
{
    const BackgroundSource *t = transport();
    return t ? t->duration() : 0;
}

QString BackgroundPlayer::timeText() const
{
    if (!transport())
        return {};
    return durationText(position()) + QStringLiteral(" / ") + durationText(duration());
}

bool BackgroundPlayer::frontOnScreen() const
{
    // A fade and a dip both start the new background at opacity 0. A fade shows it from the next frame,
    // but a dip shows the old one first.
    return m_slots[m_front]->opacity > 0 || (changing() && m_changeKind == TransitionKind::Fade);
}

void BackgroundPlayer::updateTimeLeft()
{
    // Black and the logo cover the video but don't stop it, so the time left still shows.
    const Slot &front = *m_slots[m_front];
    const BackgroundSource *t = transport();
    const bool ends = t && front.playsOnce && !t->hasEnded();
    // The duration is 0 until it's known. Until then there is no time left to show.
    const qint64 left = ends && !m_cleared && frontOnScreen() ? t->duration() - t->position() : 0;
    const QString text = left > 0 ? formatReading(left, true) : QString();
    if (text == m_timeLeft)
        return;
    m_timeLeft = text;
    emit timeLeftChanged();
}

void BackgroundPlayer::seek(qint64 ms)
{
    if (BackgroundSource *t = transport())
        t->seek(ms);
}

QString BackgroundPlayer::showingId() const
{
    return showing().toString();
}

void BackgroundPlayer::setAtEnd(const QUuid &asset, MediaAsset::AtEnd atEnd)
{
    if (m_pending && !asset.isNull() && m_pending->background.mediaAsset() == asset)
        m_pending->check.atEnd = atEnd;   // a pick that waits loads with it
    for (const auto &s : m_slots) {
        if (!asset.isNull() && s->layer.background.mediaAsset() == asset)
            s->setPlaysOnce(atEnd != MediaAsset::AtEnd::Loop);
    }
    applyAudio();
    reportShowing();
    updateTimeLeft();
}

void BackgroundPlayer::setScaling(const QUuid &asset, MediaAsset::Scaling scaling)
{
    if (asset.isNull())
        return;
    if (m_pending && m_pending->background.mediaAsset() == asset)
        m_pending->check.scaling = scaling;
    bool redraw = false;
    for (const auto &s : m_slots) {
        if (s->layer.background.mediaAsset() == asset && std::exchange(s->scaling, scaling) != scaling)
            redraw = true;
    }
    if (redraw)
        emit slotsChanged();
}

bool BackgroundPlayer::fitsAsset(const QString &scaling, const QString &kind) const
{
    return fits(scalingFromName(scaling).value_or(MediaAsset::Scaling::Default),
                kind == kindName(MediaAsset::Kind::Image) ? MediaAsset::Kind::Image : MediaAsset::Kind::Video,
                stillsFit());
}

void BackgroundPlayer::reportShowing()
{
    if (m_live)
        m_live->backgroundShowing(showing().mediaAsset(), !m_slots[m_front]->playsOnce);
}

bool BackgroundPlayer::muted() const
{
    return m_slots[m_front]->muted();
}

void BackgroundPlayer::setVolume(double volume)
{
    volume = std::clamp(volume, 0.0, 1.0);
    if (volume == m_volume)
        return;
    m_volume = volume;
    applyAudio();
    emit volumeChanged();
}

void BackgroundPlayer::applyAudio()
{
    // Clearing the layer and covering the layer both fade the sound of both slots.
    const double level = QtAudio::convertVolume(float(m_volume), QtAudio::LogarithmicVolumeScale,
                                                QtAudio::LinearVolumeScale)
                         * m_sound;
    for (int n = 0; n < 2; ++n) {
        const Slot &s = *m_slots[n];
        s.video->setVolume(s.muted() ? 0 : level * share(n));
    }
    if (muted() != m_mutedShown) {
        m_mutedShown = muted();
        emit mutedChanged();
    }
}

double BackgroundPlayer::share(int n) const
{
    const Slot &s = *m_slots[n];
    if (!changing())
        return n == m_front ? s.opacity : 0;   // a video loading in the back slot is silent
    // A dip goes through black, so each slot's sound follows its own picture (#529).
    if (m_changeKind == TransitionKind::Dip)
        return s.opacity;
    // In a fade the old picture stays opaque beneath the new picture, or fades out when there's no
    // new picture. In a push both pictures stay opaque. In both, the sound follows the change's
    // progress. The old slot's sound starts from its current level, as the old picture does
    // (m_outFrom).
    const double in = m_change.currentValue().toDouble();
    return n == m_front ? in : m_outFrom * (1 - in);
}

bool BackgroundPlayer::audible(int n) const
{
    const Slot &s = *m_slots[n];
    return s.source() == s.video.get() && !s.muted() && !s.video->paused() && m_sound > 0;
}

bool BackgroundPlayer::heard(int n) const
{
    return audible(n) && share(n) > 0;
}

bool BackgroundPlayer::isShowing(int n, const BackgroundSource *source) const
{
    return n == m_front && m_slots[n]->source() == source;
}

QImage BackgroundPlayer::image(int n) const
{
    return n == 0 || n == 1 ? m_slots[n]->still->image() : QImage();
}

BackgroundRef BackgroundPlayer::showing() const
{
    return m_slots[m_front]->layer.background;
}

BackgroundSlot BackgroundPlayer::slot(int n) const
{
    const Slot &s = *m_slots[n];
    BackgroundSlot out;
    out.opacity = s.opacity;
    out.offset = s.offset;
    out.front = n == m_front;
    if (s.layer.background.isNull())
        return out;
    if (s.layer.background.isColor()) {
        out.kind = QStringLiteral("color");
        out.color = s.layer.background.color();
        return out;
    }
    out.kind = s.kind == MediaAsset::Kind::Video ? QStringLiteral("video") : QStringLiteral("image");
    out.fit = fits(s.scaling, s.kind, stillsFit());
    const bool decoding = loading() && n != m_front;   // a still being decoded isn't drawn yet
    if (s.kind == MediaAsset::Kind::Image && !decoding)
        out.image = QUrl(QStringLiteral("image://background/%1/%2").arg(n).arg(s.imageGeneration));
    return out;
}
