#include "background/backgroundplayer.h"

#include "background/backgroundsource.h"
#include "library/medialibrary.h"

#include <QtAudio>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QSettings>

#include <algorithm>

using namespace visualis;

struct BackgroundPlayer::Slot {
    std::unique_ptr<BackgroundSource> video;
    std::unique_ptr<BackgroundSource> still;
    QUuid asset;   // null when empty
    MediaAsset::Kind kind = MediaAsset::Kind::Image;
    double opacity = 0;
    double offset = 0;              // BackgroundSlot::offset
    Transition transition;          // the layer's own as it arrived, for LiveState if the next fails
    quint64 imageGeneration = 0;   // so each new still is a new URL, which QML loads afresh
    bool playsOnce = false;
    // The layer's mute while this slot showed it (#506), kept for a fade out or a failed pick.
    std::optional<bool> layerMuted;

    bool muted() const { return layerMuted.value_or(!playsOnce); }
    void setPlaysOnce(bool once)
    {
        playsOnce = once;
        video->setPlayOnce(once);
    }

    BackgroundSource *source() const
    {
        return asset.isNull() ? nullptr : kind == MediaAsset::Kind::Video ? video.get() : still.get();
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
                if (m_live && isShowing(n, source))
                    m_live->backgroundEnded(m_slots[n]->asset);
            });
        }
        m_slots[n] = std::move(slot);
    }
    m_change.setStartValue(0.0);
    m_change.setEndValue(1.0);
    connect(&m_change, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        drawChange(value.toDouble());
        applyAudio();
        emit slotsChanged();
    });
    connect(&m_change, &QVariantAnimation::finished, this, &BackgroundPlayer::endChange);
    connect(&m_clearFade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_opacity = value.toDouble();
        emit opacityChanged();
    });
    connect(&m_soundFade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_sound = value.toDouble();
        applyAudio();
    });
    m_cutAwayFade.setEndValue(0.0);
    m_cutAwayFade.setDuration(kMinFadeMs);
    connect(&m_cutAwayFade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_cutAwaySound = value.toDouble();
        applyAudio();
    });
    connect(&m_cutAwayFade, &QVariantAnimation::finished, this, [this] {
        if (m_cutAway >= 0)
            retire(m_cutAway);
    });

    // A video that never plays (or a still that never decodes) would leave the layer saying
    // one thing and the outputs another, so a load that takes this long is given up.
    m_loadTimer.setSingleShot(true);
    m_loadTimer.setInterval(10'000);
    connect(&m_loadTimer, &QTimer::timeout, this, [this] {
        if (m_pending)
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

BackgroundPlayer::~BackgroundPlayer() = default;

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
        media->setInUse([player = QPointer(player)](const QUuid &asset) {
            const QString why = player ? player->whyInUse(asset) : QString();
            return why.isEmpty() ? why : why + QStringLiteral(". Pick another background before deleting it.");
        });
        connect(media, &MediaLibrary::atEndChanged, player, &BackgroundPlayer::setAtEnd);
    }
    return player;
}

void BackgroundPlayer::addOutput(QVideoSink *slotA, QVideoSink *slotB)
{
    m_slots[0]->video->addTarget(slotA);
    m_slots[1]->video->addTarget(slotB);
}

void BackgroundPlayer::removeOutput(QVideoSink *slotA, QVideoSink *slotB)
{
    m_slots[0]->video->removeTarget(slotA);
    m_slots[1]->video->removeTarget(slotB);
}

void BackgroundPlayer::setFillMode(const QString &mode)
{
    const QString valid = mode == QLatin1String("fit") ? mode : QStringLiteral("fill");
    if (valid == m_fillMode)
        return;
    m_fillMode = valid;
    emit fillModeChanged();
}

void BackgroundPlayer::layerChanged()
{
    // The layer as stored, so a failed pick hands back its own transition, and the transition
    // to draw changes with, which is the operator's when set (#414).
    const BackgroundLayer &layer = m_live->storedBackground();
    const Transition drawn = m_live->background().transition;
    const bool newAsset = layer.asset != m_wanted;
    int soundMs = kMinFadeMs;
    if (newAsset && !m_pending)
        m_frontCleared = m_cleared;   // what comes back if this pick fails
    // A new background un-clears the layer; the cleared one mustn't show while it loads. A change
    // under way ends first, unseen since the layer is cleared, so the cleared background stays the
    // one in front and the one it was replacing can't come back.
    if (m_cleared && !layer.cleared && newAsset) {
        finishChange();
        if (m_slots[m_front]->opacity > 0) {
            m_slots[m_front]->opacity = 0;
            emit slotsChanged();
        }
    }
    if (layer.cleared != m_cleared) {
        m_cleared = layer.cleared;
        // Clear or Show, not a pick that un-clears the layer: it's for the one on screen too, so a
        // pick still loading that fails puts that one back as the operator left the layer.
        if (!newAsset)
            m_frontCleared = m_cleared;
        // Shown again after a failed pick over it was put back cleared: it was left hidden.
        Slot &front = *m_slots[m_front];
        if (!m_cleared && !newAsset && !front.asset.isNull() && front.opacity == 0 && !changing()) {
            front.opacity = 1;
            emit slotsChanged();
        }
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
    // Every slide change lands here; only a different asset does anything.
    if (newAsset) {
        m_wanted = layer.asset;
        play(layer.asset, layer.transition, drawn);
    }
    if (!m_pending)
        m_frontCleared = m_cleared;
    applyPaused();
    applyAudio();
    if (layer.paused != m_paused) {
        m_paused = layer.paused;
        emit transportChanged();
    }
}

void BackgroundPlayer::play(const QUuid &asset, const Transition &own, const Transition &drawn)
{
    if (changing() && m_slots[m_front]->opacity == 0)
        dropUnseenChange();
    finishChange();
    cancelPending();
    if (asset == m_slots[m_front]->asset) {   // back to what's showing
        // Hidden for a pick that failed, or partway out when a dip was dropped; it stays hidden if
        // the layer went back to cleared.
        if (m_slots[m_front]->opacity < 1 && !asset.isNull() && !m_cleared) {
            m_slots[m_front]->opacity = 1;
            emit slotsChanged();
        }
        emit statusChanged();
        return;
    }
    // The next one needs the slot a cut-away video ramps out in, so its sound stops there, as a
    // change interrupted above stops the old one's.
    if (m_cutAway >= 0)
        retire(m_cutAway);
    Slot &next = back();
    if (asset.isNull()) {
        m_pending = Pending{asset, own, drawn};
        swapIn();
        return;
    }
    // LiveState checked it a moment ago; this finds the file, which may have gone since.
    const MediaCheck check = m_live->checkMedia(asset);
    if (!check.ok() || check.path.isEmpty()) {
        refuse(asset, check.message.isEmpty() ? QStringLiteral("The background's file can't be found.") : check.message);
        return;
    }
    next.asset = asset;
    next.kind = check.kind;
    next.setPlaysOnce(check.atEnd != MediaAsset::AtEnd::Loop);
    next.layerMuted.reset();
    m_pending = Pending{asset, own, drawn};
    next.source()->load(check.path);
    m_loadTimer.start();
    emit statusChanged();
}

void BackgroundPlayer::refuse(const QUuid &asset, const QString &why)
{
    if (!m_live)
        return;
    const BackgroundSource *t = transport();   // still the old background, paused or not
    const Slot &front = *m_slots[m_front];
    const BackgroundLayer old{showing(), m_frontCleared, front.transition, t && t->paused(), false,
                              front.layerMuted};
    m_live->backgroundFailed(asset, old, why);
}

void BackgroundPlayer::giveUp(const QString &why)
{
    const QUuid asset = m_pending->asset;
    cancelPending();
    emit statusChanged();
    refuse(asset, QStringLiteral("The background can't be shown: %1").arg(why));
}

QString BackgroundPlayer::whyInUse(const QUuid &asset) const
{
    if (asset.isNull())
        return {};
    if (asset == showing())
        return m_cleared ? QStringLiteral("it's the current background (cleared)") : QStringLiteral("it's the live background");
    if (m_pending && m_pending->asset == asset)
        return QStringLiteral("it's loading as the background");
    return {};
}

void BackgroundPlayer::setLoadTimeout(int ms)
{
    m_loadTimer.setInterval(ms);
}

void BackgroundPlayer::sourceReady(int n, BackgroundSource *source)
{
    if (m_pending && n != m_front && m_slots[n]->source() == source)
        swapIn();
}

void BackgroundPlayer::sourceFailed(int n, BackgroundSource *source, const QString &why)
{
    if (m_pending && n != m_front && m_slots[n]->source() == source)
        giveUp(why);
}

void BackgroundPlayer::swapIn()
{
    m_loadTimer.stop();
    const Pending pending = *std::exchange(m_pending, std::nullopt);
    const Transition &transition = pending.drawn;
    const int old = m_front;
    m_front = 1 - m_front;
    Slot &in = *m_slots[m_front];
    in.transition = pending.own;
    m_changeKind = transition.kind;
    if (!in.asset.isNull() && in.kind == MediaAsset::Kind::Image)
        ++in.imageGeneration;
    // The old one starts from its current state. If it was cleared, it stays hidden.
    m_outFrom = m_slots[old]->opacity;
    if (transition.kind != TransitionKind::Cut && transition.ms > 0) {
        drawChange(0);
        m_change.setDuration(transition.ms);
        m_change.start();
    } else {
        drawChange(1);
        cutAway(old);
    }
    applyPaused();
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
    const TransitionMix mix = transitionMix(m_changeKind, progress, !in.asset.isNull());
    in.opacity = mix.inOpacity;
    in.offset = mix.inOffset;
    out.opacity = m_outFrom * mix.outOpacity;
    out.offset = mix.outOffset;
}

void BackgroundPlayer::dropUnseenChange()
{
    m_change.stop();
    const int unseen = m_front;
    m_front = 1 - m_front;
    retire(unseen);
    applyPaused();
    applyAudio();
    reportShowing();
    emit slotsChanged();
    emit transportChanged();
    emit positionChanged();
}

void BackgroundPlayer::finishChange()
{
    if (!changing())
        return;
    m_change.stop();
    endChange();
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
    m_loadTimer.stop();
    m_pending.reset();
    retire(1 - m_front);
}

void BackgroundPlayer::retire(int n)
{
    if (n == m_cutAway) {
        m_cutAway = -1;
        m_cutAwayFade.stop();
    }
    Slot &s = *m_slots[n];
    s.video->stop();
    s.still->stop();
    s.asset = QUuid();
    s.opacity = 0;
    s.offset = 0;
}

void BackgroundPlayer::cutAway(int n)
{
    Slot &s = *m_slots[n];
    // Its share of the sound until now: the old slot's, as a change draws it (m_outFrom).
    const double share = s.source() == s.video.get() && !s.muted() && !s.video->paused() ? m_outFrom : 0;
    if (share == 0 || m_sound == 0) {
        retire(n);
        return;
    }
    s.still->stop();
    s.asset = QUuid();
    s.opacity = 0;
    s.offset = 0;
    m_cutAway = n;
    m_cutAwaySound = share;
    m_cutAwayFade.setStartValue(share);
    m_cutAwayFade.start();
}

QString BackgroundPlayer::status() const
{
    if (m_pending)
        return QStringLiteral("Loading");
    const BackgroundSource *front = m_slots[m_front]->source();
    return front ? front->status() : QStringLiteral("No background");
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
    return !front.asset.isNull() && front.kind == MediaAsset::Kind::Video ? front.video.get() : nullptr;
}

void BackgroundPlayer::applyPaused()
{
    BackgroundSource *t = transport();
    if (t && m_live && m_slots[m_front]->asset == m_live->background().asset)
        t->setPaused(m_live->background().paused);
}

bool BackgroundPlayer::hasTransport() const
{
    return transport();
}

bool BackgroundPlayer::paused() const
{
    return m_paused;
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

void BackgroundPlayer::seek(qint64 ms)
{
    if (BackgroundSource *t = transport())
        t->seek(ms);
}

QString BackgroundPlayer::showingId() const
{
    return showing().isNull() ? QString() : showing().toString(QUuid::WithoutBraces);
}

void BackgroundPlayer::setAtEnd(const QUuid &asset, MediaAsset::AtEnd atEnd)
{
    for (const auto &s : m_slots) {
        if (!asset.isNull() && s->asset == asset)
            s->setPlaysOnce(atEnd != MediaAsset::AtEnd::Loop);
    }
    applyAudio();
    reportShowing();
}

void BackgroundPlayer::reportShowing()
{
    if (m_live)
        m_live->backgroundShowing(showing(), !m_slots[m_front]->playsOnce);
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
    // The front video takes the layer's mute, as applyPaused gives it the layer's pause.
    Slot &front = *m_slots[m_front];
    if (m_live && !front.asset.isNull() && front.asset == m_live->background().asset)
        front.layerMuted = m_live->background().muted;
    // Clearing and covering the layer fade both slots' sound. During a fade between backgrounds the
    // old one's sound fades out as the new one's fades in. A video loading in the back slot is silent.
    const double level = QtAudio::convertVolume(float(m_volume), QtAudio::LogarithmicVolumeScale,
                                                QtAudio::LinearVolumeScale)
                         * m_sound;
    // How far a change between backgrounds has progressed, for any kind. A push keeps both opaque.
    const double in = changing() ? m_change.currentValue().toDouble() : m_slots[m_front]->opacity;
    for (int n = 0; n < 2; ++n) {
        const Slot &s = *m_slots[n];
        if (n == m_cutAway) {
            s.video->setVolume(level * m_cutAwaySound);
            continue;
        }
        // The old one's sound goes from where it was, as its picture does (m_outFrom).
        const double share = n == m_front ? in : changing() ? m_outFrom * (1 - in) : 0;
        s.video->setVolume(s.muted() ? 0 : level * share);
    }
    if (muted() != m_mutedShown) {
        m_mutedShown = muted();
        emit mutedChanged();
    }
}

bool BackgroundPlayer::isShowing(int n, const BackgroundSource *source) const
{
    return n == m_front && m_slots[n]->source() == source;
}

QImage BackgroundPlayer::image(int n) const
{
    return n == 0 || n == 1 ? m_slots[n]->still->image() : QImage();
}

QUuid BackgroundPlayer::showing() const
{
    return m_slots[m_front]->asset;
}

BackgroundSlot BackgroundPlayer::slot(int n) const
{
    const Slot &s = *m_slots[n];
    BackgroundSlot out;
    out.opacity = s.opacity;
    out.offset = s.offset;
    out.front = n == m_front;
    if (s.asset.isNull())
        return out;
    out.kind = s.kind == MediaAsset::Kind::Video ? QStringLiteral("video") : QStringLiteral("image");
    const bool loading = m_pending && n != m_front;   // a still being decoded isn't drawn yet
    if (s.kind == MediaAsset::Kind::Image && !loading)
        out.image = QUrl(QStringLiteral("image://background/%1/%2").arg(n).arg(s.imageGeneration));
    return out;
}
