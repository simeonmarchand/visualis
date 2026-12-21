#include "video/videoplayer.h"

#include <QMediaPlayer>
#include <QTimer>

#include <chrono>

using namespace std::chrono_literals;

namespace {
// AVFoundation's teardown of an unloaded item takes milliseconds, even under the stress test's load
// (tst_videostress). Qt emits no signal when the teardown finishes, so this grace period is a wide
// margin, not a guarantee.
constexpr auto kTeardownGrace = 10s;
} // namespace

QtVideoPlayer::QtVideoPlayer(QObject *parent)
    : VideoPlayer(parent)
    , m_player(new QMediaPlayer(this))
{
    connect(m_player, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error, const QString &message) { emit errorOccurred(message); });
    connect(m_player, &QMediaPlayer::positionChanged, this, &VideoPlayer::positionChanged);
    connect(m_player, &QMediaPlayer::durationChanged, this, &VideoPlayer::durationChanged);
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::EndOfMedia)
            emit ended();
    });
}

// While AVFoundation tears down a player's item, a decoder callback can hold the last reference to
// the player's video output. If deleting the QMediaPlayer releases Qt's reference at that moment,
// the video output is freed inside that callback. Freeing it there deadlocks with the teardown, and
// the GUI thread blocks waiting on the deadlock (#548). So the Qt player unloads its source now,
// which starts the teardown. It keeps its video output until it is deleted, one grace period later.
// Clicking quickly through backgrounds can leave several of these Qt players waiting to be deleted
// at once. Each one has already released its decoder. A Qt player still waiting when the app quits
// is never deleted, which is harmless at exit.
//
// Once detached from its sink, Qt's renderer produces no frames, so it never uses the sink's GPU
// context again. Frames it already produced have their own texture cache. So the sink and that GPU
// context can be deleted before the Qt player.
QtVideoPlayer::~QtVideoPlayer()
{
    m_player->disconnect(this);   // the signals of the unload below don't reach the owner mid-delete
    m_player->stop();
    m_player->setVideoSink(nullptr);
    m_player->setAudioOutput(nullptr);
    m_player->setSource({});
    m_player->setParent(nullptr);   // outlives this wrapper
    QTimer::singleShot(kTeardownGrace, m_player, &QObject::deleteLater);
}

void QtVideoPlayer::setSource(const QUrl &source) { m_player->setSource(source); }
void QtVideoPlayer::setVideoSink(QVideoSink *sink) { m_player->setVideoSink(sink); }
void QtVideoPlayer::setAudioOutput(QAudioOutput *output) { m_player->setAudioOutput(output); }
QAudioOutput *QtVideoPlayer::audioOutput() const { return m_player->audioOutput(); }
void QtVideoPlayer::setLooping(bool looping) { m_player->setLoops(looping ? QMediaPlayer::Infinite : QMediaPlayer::Once); }
void QtVideoPlayer::play() { m_player->play(); }
void QtVideoPlayer::pause() { m_player->pause(); }
void QtVideoPlayer::stop() { m_player->stop(); }
void QtVideoPlayer::setPosition(qint64 ms) { m_player->setPosition(ms); }
qint64 QtVideoPlayer::position() const { return m_player->position(); }
qint64 QtVideoPlayer::duration() const { return m_player->duration(); }
