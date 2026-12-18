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
    Transition transition;          // the one it arrived with, for LiveState if the next fails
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
    m_fade.setStartValue(0.0);
    m_fade.setEndValue(1.0);
    connect(&m_fade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        const double t = value.toDouble();
        m_fadeProgress = t;
        Slot &in = *m_slots[m_front];
        Slot &out = back();
        switch (in.transition.kind) {
        case TransitionKind::Dip:   // out over the first half, in over the second
            out.opacity = m_outFrom * std::max(0.0, 1 - 2 * t);
            in.opacity = std::max(0.0, 2 * t - 1);
            break;
        case TransitionKind::Push:
            in.offset = 1 - t;
            out.offset = -t;
            break;
        default:
            in.opacity = t;
            if (in.asset.isNull())   // fading to nothing: the old one fades out over black instead
                out.opacity = m_outFrom * (1 - t);
        }
        applyAudio();
        emit slotsChanged();
    });
    connect(&m_fade, &QVariantAnimation::finished, this, &BackgroundPlayer::endFade);
    connect(&m_clearFade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_opacity = value.toDouble();
        emit opacityChanged();
    });
    connect(&m_soundFade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_sound = value.toDouble();
        applyAudio();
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
    const BackgroundLayer &layer = m_live->background();
    const bool changing = layer.asset != m_wanted;
    int soundMs = kMinFadeMs;
    if (changing && !m_pending)
        m_frontCleared = m_cleared;   // what comes back if this pick fails
    // A new background un-clears the layer; the cleared one mustn't show while it loads.
    if (m_cleared && !layer.cleared && changing && m_slots[m_front]->opacity > 0) {
        m_slots[m_front]->opacity = 0;
        emit slotsChanged();
    }
    if (layer.cleared != m_cleared) {
        m_cleared = layer.cleared;
        // Shown again after a failed pick over it was put back cleared: it was left hidden.
        Slot &front = *m_slots[m_front];
        if (!m_cleared && !changing && !front.asset.isNull() && front.opacity == 0 && !fading()) {
            front.opacity = 1;
            emit slotsChanged();
        }
        const double target = m_cleared ? 0 : 1;
        m_clearFade.stop();
        // fade_background fades even when the layer's transition is a cut, so the fade never takes 0 ms.
        const int ms = layer.forceFade ? std::max(layer.transition.ms, kMinFadeMs) : layer.transition.ms;
        // A dip or a push clears and shows the whole layer with a fade.
        if ((layer.forceFade || layer.transition.kind != TransitionKind::Cut) && ms > 0) {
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
    if (changing) {
        m_wanted = layer.asset;
        play(layer.asset, layer.transition);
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

void BackgroundPlayer::play(const QUuid &asset, const Transition &transition)
{
    finishFade();
    cancelPending();
    if (asset == m_slots[m_front]->asset) {   // back to what's showing
        // Hidden for a pick that failed; it stays hidden if the layer went back to cleared.
        if (m_slots[m_front]->opacity == 0 && !asset.isNull() && !m_cleared) {
            m_slots[m_front]->opacity = 1;
            emit slotsChanged();
        }
        emit statusChanged();
        return;
    }
    Slot &next = back();
    if (asset.isNull()) {
        m_pending = Pending{asset, transition};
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
    m_pending = Pending{asset, transition};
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
    const Transition transition = std::exchange(m_pending, std::nullopt)->transition;
    const int old = m_front;
    m_front = 1 - m_front;
    Slot &in = *m_slots[m_front];
    in.transition = transition;
    if (!in.asset.isNull() && in.kind == MediaAsset::Kind::Image)
        ++in.imageGeneration;
    if (transition.kind != TransitionKind::Cut && transition.ms > 0) {
        // A push slides in opaque. A dip, or a fade to nothing, fades the old one out from how it
        // is now: cleared, it stays hidden.
        in.opacity = transition.kind == TransitionKind::Push ? 1 : 0;
        in.offset = transition.kind == TransitionKind::Push ? 1 : 0;
        m_outFrom = m_slots[old]->opacity;
        m_fadeProgress = 0;
        m_fade.setDuration(transition.ms);
        m_fade.start();
    } else {
        in.opacity = 1;
        retire(old);
    }
    applyPaused();
    applyAudio();
    reportShowing();
    emit slotsChanged();
    emit statusChanged();
    emit transportChanged();
    emit positionChanged();
}

void BackgroundPlayer::finishFade()
{
    if (!fading())
        return;
    m_fade.stop();
    endFade();
}

void BackgroundPlayer::endFade()
{
    m_slots[m_front]->opacity = 1;
    m_slots[m_front]->offset = 0;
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
    Slot &s = *m_slots[n];
    s.video->stop();
    s.still->stop();
    s.asset = QUuid();
    s.opacity = 0;
    s.offset = 0;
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
    // How far a change between backgrounds has got, whatever its kind: a push keeps both opaque.
    const double in = fading() ? m_fadeProgress : m_slots[m_front]->opacity;
    for (int n = 0; n < 2; ++n) {
        const Slot &s = *m_slots[n];
        const double share = n == m_front ? in : fading() ? 1 - in : 0;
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
