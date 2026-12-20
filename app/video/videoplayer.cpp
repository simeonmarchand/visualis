#include "video/videoplayer.h"

#include <QMediaPlayer>
#include <QTimer>

#include <chrono>

using namespace std::chrono_literals;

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

// While AVFoundation tears down a player's item, a decoder callback can hold the last reference to
// the player's video output. If deleting the QMediaPlayer releases Qt's reference then, the output
// is freed inside that callback and deadlocks with the teardown, and the GUI thread then blocks
// behind it (#548). Unloading the source starts the teardown now; the output is released when the
// player is deleted, long after the teardown has finished. A player still waiting when the app
// quits is never deleted, which is harmless at exit.
void QtVideoPlayer::dispose()
{
    disconnect();   // nothing from the old source reaches the engine
    m_player->stop();
    m_player->setVideoSink(nullptr);
    m_player->setAudioOutput(nullptr);
    m_player->setSource({});
    setParent(nullptr);
    QTimer::singleShot(10s, this, &QObject::deleteLater);
}
