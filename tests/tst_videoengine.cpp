#include "avfoundationtestsupport.h"
#include "background/backgroundplayer.h"
#include "background/backgroundsource.h"
#include "live/livestate.h"
#include "output/platformdisplay.h"
#include "video/videoengine.h"
#include "video/videoplayer.h"

#include <QAudioOutput>
#include <QDir>
#include <QGuiApplication>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QPointer>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVideoFrame>
#include <QVideoFrameFormat>
#include <QtTest>

#include <atomic>
#include <chrono>
#include <cstdio>

using namespace std::chrono_literals;
using namespace visualis;

// Under load, tests that played through AVFoundation hit Qt Test's function timeout with the GUI
// thread stuck inside AVFoundation (#459). On macOS, Qt Test prints no stack. On any fatal error,
// including that timeout, this handler samples the process. It writes the sample to the log and
// to a file that the next run doesn't overwrite.
static std::atomic<QtMessageHandler> qtTestMessageHandler = nullptr;

static void sampleOnFatal(QtMsgType type, const QMessageLogContext &context, const QString &message)
{
#ifdef Q_OS_MACOS
    if (type == QtFatalMsg) {
        // First, so ctest's cut of a long log still keeps which function failed.
        const char *function = QTest::currentTestFunction();
        std::fprintf(stderr, "Fatal error in %s: %s; sampling the process...\n",
                     function ? function : "(no test function)", qPrintable(message));
        const qint64 pid = QCoreApplication::applicationPid();
        avfoundationtest::sampleProcess(
            QDir::temp().filePath(QStringLiteral("tst_videoengine-fatal-%1.txt").arg(pid)), 5);
    }
#endif
    if (QtMessageHandler forward = qtTestMessageHandler.load())
        forward(type, context, message);
}

namespace {

// Stands in for AVFoundation (#459). It decodes nothing on its own. The test delivers its frames,
// ends it, fails it, and moves the engine's clock. So these tests don't depend on this Mac's
// displays being awake or on how fast a loaded Mac decodes.
class FakePlayer : public VideoPlayer
{
    Q_OBJECT

public:
    using VideoPlayer::VideoPlayer;

    void setSource(const QUrl &source) override { m_source = source; }
    void setVideoSink(QVideoSink *sink) override { m_sink = sink; }
    void setAudioOutput(QAudioOutput *output) override { m_audio = output; }
    QAudioOutput *audioOutput() const override { return m_audio; }
    void setLooping(bool looping) override { m_looping = looping; }
    void play() override { m_playing = true; }
    void pause() override
    {
        m_playing = false;
        ++m_pauses;
    }
    void stop() override { m_playing = false; }
    void setPosition(qint64 ms) override
    {
        m_position = ms;
        emit positionChanged(ms);
    }
    qint64 position() const override { return m_position; }
    qint64 duration() const override { return m_duration; }

    QUrl source() const { return m_source; }
    bool isPlaying() const { return m_playing; }
    bool isLooping() const { return m_looping; }
    int pauses() const { return m_pauses; }

    // The frame at the current position, as the decoder would deliver it.
    void deliverFrame()
    {
        QTEST_ASSERT(m_sink);
        QVideoFrame frame(QVideoFrameFormat(QSize(16, 9), QVideoFrameFormat::Format_BGRA8888));
        frame.setStartTime(m_position * 1000);
        frame.setEndTime((m_position + 33) * 1000);
        m_sink->setVideoFrame(frame);
    }
    void setDuration(qint64 ms)
    {
        m_duration = ms;
        emit durationChanged(ms);
    }
    // A pass that doesn't loop reached its end.
    void finish()
    {
        QTEST_ASSERT(!m_looping);
        m_position = m_duration;
        emit ended();
    }
    void fail(const QString &message) { emit errorOccurred(message); }

private:
    QVideoSink *m_sink = nullptr;
    QAudioOutput *m_audio = nullptr;
    QUrl m_source;
    bool m_playing = false;
    bool m_looping = true;
    int m_pauses = 0;
    qint64 m_position = 0;
    qint64 m_duration = 2000;
};

// Never read, because FakePlayer opens nothing.
const QUrl kClip = QUrl::fromLocalFile(QStringLiteral("/synthetic/pattern.mp4"));

} // namespace

// Most tests drive the engine through FakePlayer and a clock they move themselves. Each test sets
// the displays' state instead of reading it from this Mac. The last two tests play through
// AVFoundation itself.
class VideoEngineTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Install this handler here, not in main. qExec installs Qt Test's handler, and this
        // handler forwards to it.
        qtTestMessageHandler = qInstallMessageHandler(sampleOnFatal);

        // A 2-second clip of ffmpeg's test pattern for the AVFoundation test. Without ffmpeg, that
        // test is skipped.
        if (QStandardPaths::findExecutable("ffmpeg").isEmpty())
            return;
        QVERIFY(m_dir.isValid());
        m_clip = m_dir.filePath("pattern.mp4");
        QVERIFY(avfoundationtest::makeTestClip(m_clip, "testsrc", QSize(320, 180), 2));
    }

    void playsIntoEveryTarget()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink a, b;
        auto framesA = countFrames(&a), framesB = countFrames(&b);
        engine.addTarget(&a);
        engine.addTarget(&b);
        QCOMPARE(engine.status(), QStringLiteral("No background"));
        QSignalSpy playing(&engine, &VideoEngine::playing);

        engine.setSource(kClip);
        FakePlayer *player = fakePlayer();
        QVERIFY(player);
        QCOMPARE(player->source(), kClip);
        QVERIFY(player->isPlaying());
        QVERIFY(player->isLooping());
        QCOMPARE(engine.status(), QStringLiteral("Loading"));

        player->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
        QCOMPARE(playing.count(), 1);   // the background player swaps a video in on this (#98)
        QCOMPARE(*framesA, 1);
        QCOMPARE(*framesB, 1);
    }

    // A stage picture box's background view takes its sinks out before they're destroyed (#392),
    // so the decoder thread never delivers to a sink that's being torn down.
    void aRemovedTargetGetsNoMoreFrames()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink kept, removed;
        auto framesKept = countFrames(&kept), framesRemoved = countFrames(&removed);
        engine.addTarget(&kept);
        engine.addTarget(&removed);
        engine.setSource(kClip);
        fakePlayer()->deliverFrame();

        engine.removeTarget(&removed);
        fakePlayer()->deliverFrame();
        QCOMPARE(*framesKept, 2);
        QCOMPARE(*framesRemoved, 1);
    }

    // A view added after a frame, such as a stage picture box while the video is paused (#361),
    // shows that frame at once rather than black until the next one (#392).
    void aTargetAddedLateGetsTheLastFrame()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink first;
        engine.addTarget(&first);
        engine.setSource(kClip);
        fakePlayer()->setPosition(700);
        fakePlayer()->deliverFrame();
        engine.setPaused(true);

        QVideoSink late;
        engine.addTarget(&late);
        QVERIFY(late.videoFrame().isValid());
        QCOMPARE(late.videoFrame().startTime(), 700'000);

        engine.setSource({});   // and a new source doesn't hand out the old picture
        QVideoSink afterClear;
        engine.addTarget(&afterClear);
        QVERIFY(!afterClear.videoFrame().isValid());
    }

    // Soak finding 9. The decoder stopped delivering frames for seconds.
    void aStalledPlayerIsRestartedAndTheOperatorTold()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(kClip);
        // A QPointer, not a raw pointer: the replacement is often allocated at the address the
        // stalled player was freed from, so comparing addresses could see "the same player"
        // (#87). The guard clears when that player is destroyed.
        QPointer<FakePlayer> stalled = fakePlayer();
        stalled->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));

        advance(1500ms);   // no frame for longer than the watchdog's 1 s
        QTRY_COMPARE(engine.restartCount(), 1);
        QVERIFY(!engine.alert().isEmpty());
        QVERIFY(sink.videoFrame().isValid());   // outputs keep the last frame meanwhile

        QTRY_VERIFY(stalled.isNull());   // the stalled player was destroyed...
        FakePlayer *restarted = nullptr;
        QTRY_VERIFY((restarted = fakePlayer()));   // ...and a new one plays at once
        QVERIFY(restarted->isPlaying());
        restarted->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
        QVERIFY(!engine.alert().isEmpty());   // the operator still sees that it happened
    }

    // AVFoundation delivers no frames while every display sleeps, and that is not a failure (#61).
    // Waking must restart the player at once, not at the next backed-off restart. The new player is
    // playing when setDisplaysAsleep(false) returns, which the test checks without a clock.
    void sleepingDisplaysAreNotAFailureAndWakeResumesAtOnce()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(kClip);
        QPointer<FakePlayer> asleep = fakePlayer();
        asleep->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));

        engine.setDisplaysAsleep(true);
        advance(1500ms);   // no frames while the displays sleep
        QTRY_VERIFY(asleep.isNull());   // the watchdog gave up on it
        QCOMPARE(engine.status(), QStringLiteral("Paused while the displays sleep"));
        QCOMPARE(engine.restartCount(), 0);
        QVERIFY(engine.alert().isEmpty());
        QVERIFY(sink.videoFrame().isValid());   // outputs keep the last frame

        advance(8h);   // however long they sleep, nothing restarts, so the backoff never grows
        QTest::qWait(300);
        QVERIFY(!fakePlayer());
        QCOMPARE(engine.restartCount(), 0);

        engine.setDisplaysAsleep(false);
        QCOMPARE(engine.status(), QStringLiteral("Loading"));   // restarted, not waiting on a timer
        FakePlayer *woken = fakePlayer();
        QVERIFY(woken);
        QVERIFY(woken->isPlaying());
        woken->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
        QCOMPARE(engine.restartCount(), 0);
        QVERIFY(engine.alert().isEmpty());
    }

    void clearingTheSourceStopsAndBlanksTheOutputs()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(kClip);
        fakePlayer()->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));

        engine.setSource({});
        QCOMPARE(engine.status(), QStringLiteral("No background"));
        QVERIFY(!fakePlayer());
        QVERIFY(!sink.videoFrame().isValid());
        advance(5s);
        QTest::qWait(300);
        QCOMPARE(engine.restartCount(), 0);   // stopping on purpose isn't a stall
    }

    // #361: a paused background keeps its frame on the outputs and doesn't count as a stall. Play
    // resumes from that frame.
    void pausingHoldsTheFrameWithoutTrippingTheWatchdog()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(kClip);
        QPointer<FakePlayer> player = fakePlayer();
        player->setPosition(400);
        player->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));

        engine.setPaused(true);
        QVERIFY(engine.paused());
        QCOMPARE(engine.status(), QStringLiteral("Paused"));
        QVERIFY(!player->isPlaying());
        advance(5s);   // past the watchdog's 1 s
        QTest::qWait(300);
        QCOMPARE(engine.restartCount(), 0);
        QCOMPARE(engine.status(), QStringLiteral("Paused"));
        QCOMPARE(sink.videoFrame().startTime(), 400'000);

        engine.setPaused(false);
        QVERIFY(player);   // the same player, so it goes on from that frame
        QVERIFY(player->isPlaying());
        QCOMPARE(player->position(), 400);
        player->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
        QCOMPARE(engine.restartCount(), 0);
    }

    void seekingMovesThePosition()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(kClip);
        QPointer<FakePlayer> player = fakePlayer();
        QSignalSpy transport(&engine, &VideoEngine::transportChanged);
        player->setDuration(3000);
        QCOMPARE(transport.count(), 1);
        QCOMPARE(engine.duration(), 3000);

        engine.setPaused(true);
        engine.seek(1500);
        QCOMPARE(engine.position(), 1500);

        // Waking the displays leaves a paused player alone: a restart would start over at 0.
        engine.setDisplaysAsleep(true);
        engine.setDisplaysAsleep(false);
        QVERIFY(player);
        QVERIFY(engine.paused());
        QCOMPARE(engine.status(), QStringLiteral("Paused"));
        QCOMPARE(engine.position(), 1500);
    }

    // #495: a video set to play once stops on its last frame, and the watchdog doesn't report the
    // end as a stall. Play starts the video over from the beginning.
    void aVideoSetToPlayOnceHoldsItsLastFrameUntilPlayedAgain()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setPlayOnce(true);
        QSignalSpy ended(&engine, &VideoEngine::ended);
        engine.setSource(kClip);
        QPointer<FakePlayer> player = fakePlayer();
        QVERIFY(!player->isLooping());
        player->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));

        player->setPosition(1967);
        player->deliverFrame();
        player->finish();
        QCOMPARE(ended.count(), 1);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        advance(5s);   // past the watchdog's 1 s
        QTest::qWait(300);
        QCOMPARE(engine.restartCount(), 0);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        QVERIFY(engine.alert().isEmpty());
        QCOMPARE(sink.videoFrame().startTime(), 1'967'000);

        // LiveState::backgroundEnded pauses the layer at the end, which changes nothing on screen.
        // The player isn't paused either, because AVFoundation may show the first frame then.
        engine.setPaused(true);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        QCOMPARE(player->pauses(), 0);
        // Waking the displays leaves the video on its last frame. A restart would play it again.
        engine.setDisplaysAsleep(true);
        engine.setDisplaysAsleep(false);
        QVERIFY(player);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        QCOMPARE(player->position(), 2000);

        engine.setPaused(false);
        QCOMPARE(player->position(), 0);
        QVERIFY(player->isPlaying());
        player->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
        player->finish();   // and plays once again
        QCOMPARE(ended.count(), 2);
        QCOMPARE(engine.restartCount(), 0);
    }

    // #495: to the background player, a video that played once to its end is paused. A refused
    // pick puts the old background back with the source's paused state, so the transport then
    // offers Play, and Play starts the video over.
    void anEndedVideoSourceCountsAsPaused()
    {
        VideoSource source(fakeBackend());
        QVideoSink sink;
        source.addTarget(&sink);
        source.setPlayOnce(true);
        QSignalSpy ended(&source, &BackgroundSource::ended);
        source.load(kClip.toLocalFile());
        FakePlayer *player = fakePlayer();
        player->deliverFrame();
        QTRY_COMPARE(source.status(), QStringLiteral("Playing"));
        QVERIFY(!source.paused());
        QVERIFY(!source.hasEnded());

        player->finish();
        QCOMPARE(ended.count(), 1);
        QVERIFY(source.paused());
        QVERIFY(source.hasEnded());

        source.setPaused(true);    // the layer, put back paused
        source.setPaused(false);   // Play
        QCOMPARE(player->position(), 0);
        player->deliverFrame();
        QTRY_COMPARE(source.status(), QStringLiteral("Playing"));
        QVERIFY(!source.paused());
    }

    // Reaching the end changes what paused() and hasEnded() return, and so does scrubbing away from
    // it, so both are transport changes. Each signal is emitted once the new state can be read.
    void endingAndScrubbingBackAreTransportChanges()
    {
        VideoSource source(fakeBackend());
        QVideoSink sink;
        source.addTarget(&sink);
        source.setPlayOnce(true);
        source.load(kClip.toLocalFile());
        FakePlayer *player = fakePlayer();
        player->deliverFrame();
        QTRY_COMPARE(source.status(), QStringLiteral("Playing"));
        QList<bool> ended;
        connect(&source, &BackgroundSource::transportChanged, this, [&] { ended << source.hasEnded(); });

        player->finish();
        QCOMPARE(ended, QList<bool>{true});
        source.seek(500);
        QCOMPARE(ended, (QList<bool>{true, false}));
        QCOMPARE(player->position(), 500);
        source.seek(900);   // an ordinary scrub changes only the position
        QCOMPARE(ended.size(), 2);
    }

    // Stopping the engine's player reports a transport change. The background player can be destroyed
    // with a video on screen, for example when the app quits. It must not act on that change, because
    // its slots are already being destroyed.
    void aBackgroundPlayerGoesAwayWhileItsVideoPlays()
    {
        const auto shown = pickVideo(MediaAsset::AtEnd::Loop);
        QVERIFY(fakePlayer());
        fakePlayer()->deliverFrame();
        QTRY_COMPARE(shown->player->showing().mediaAsset(), shown->video);
        shown->player.reset();
        QVERIFY(!fakePlayer());
    }

    // The time left that the stage shows, from the player's own position, length and end (#563).
    void theTimeLeftFollowsThePlayer()
    {
        const auto shown = pickVideo(MediaAsset::AtEnd::Hold);
        const BackgroundPlayer &background = *shown->player;
        FakePlayer *player = fakePlayer();
        QVERIFY(player);
        player->setDuration(0);   // not read from the file yet
        player->deliverFrame();
        QTRY_COMPARE(background.showing().mediaAsset(), shown->video);
        QCOMPARE(background.timeLeft(), QString());

        player->setDuration(90'000);
        QCOMPARE(background.timeLeft(), QStringLiteral("1:30"));
        player->setPosition(89'500);
        QCOMPARE(background.timeLeft(), QStringLiteral("0:01"));
        player->finish();
        QCOMPARE(background.timeLeft(), QString());
        QVERIFY(shown->live.background().paused);

        shown->player->seek(60'000);
        QCOMPARE(background.timeLeft(), QStringLiteral("0:30"));
    }

    // #495: a video that ended while the layer had moved on is still unpaused. Picking it again
    // asks it to play, and that starts it over rather than leaving Pause over its last frame.
    void playingAnEndedVideoThatWasNeverPausedStartsItOver()
    {
        VideoSource source(fakeBackend());
        QVideoSink sink;
        source.addTarget(&sink);
        source.setPlayOnce(true);
        source.load(kClip.toLocalFile());
        FakePlayer *player = fakePlayer();
        player->deliverFrame();
        player->finish();
        QCOMPARE(source.status(), QStringLiteral("Ended"));

        source.setPaused(false);
        QCOMPARE(player->position(), 0);
        QVERIFY(player->isPlaying());
        player->deliverFrame();
        QTRY_COMPARE(source.status(), QStringLiteral("Playing"));
        QVERIFY(!source.paused());
    }

    // #495: a changed end action applies to the playing video at once, without a restart.
    void switchingToPlayOnceEndsThePassInProgress()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        QSignalSpy ended(&engine, &VideoEngine::ended);
        engine.setSource(kClip);
        QPointer<FakePlayer> player = fakePlayer();
        player->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));

        engine.setPlayOnce(true);
        QVERIFY(!player->isLooping());
        player->finish();
        QCOMPARE(ended.count(), 1);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));

        // After a switch back to looping, Play starts the video over, and it keeps playing past the
        // end.
        engine.setPlayOnce(false);
        QVERIFY(player->isLooping());
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        engine.setPaused(true);
        engine.setPaused(false);
        QCOMPARE(player->position(), 0);
        player->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
        QVERIFY(player);   // the same player throughout
        QCOMPARE(engine.restartCount(), 0);
    }

    // #495: scrubbing an ended video shows the frame at the new position, paused, and Play
    // continues from that frame.
    void scrubbingAnEndedVideoPausesItThere()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setPlayOnce(true);
        engine.setSource(kClip);
        FakePlayer *player = fakePlayer();
        player->deliverFrame();
        player->finish();
        engine.setPaused(true);

        engine.seek(500);
        QCOMPARE(engine.status(), QStringLiteral("Paused"));
        QCOMPARE(player->position(), 500);
        QCOMPARE(player->pauses(), 1);
        engine.setPaused(false);
        QVERIFY(player->isPlaying());
        QCOMPARE(player->position(), 500);
    }

    void aNewSourceStartsPlaying()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(kClip);
        fakePlayer()->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
        engine.setPaused(true);

        engine.setSource({});
        QVERIFY(!engine.paused());
        engine.setSource(kClip);
        QVERIFY(fakePlayer()->isPlaying());
        fakePlayer()->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
    }

    void anErrorIsReportedAndTheWatchdogRetries()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(kClip);
        fakePlayer()->fail(QStringLiteral("unsupported format"));
        QCOMPARE(engine.status(), QStringLiteral("Can't play: unsupported format"));
        QVERIFY(engine.alert().contains(QStringLiteral("unsupported format")));

        advance(6s);   // no first frame within the watchdog's 5 s
        QTRY_COMPARE(engine.restartCount(), 1);
    }

    // #506: a video plays its sound once the volume is above 0. The player gets an audio output on
    // the default device, at that volume.
    void aVolumeAboveZeroPlaysTheAudioTrack()
    {
        const QAudioDevice device = QMediaDevices::defaultAudioOutput();
        if (device.isNull())
            QSKIP("no audio output device");
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setVolume(0.5f);
        engine.setSource(kClip);
        FakePlayer *player = fakePlayer();
        QVERIFY(player->audioOutput());
        QCOMPARE(player->audioOutput()->device(), device);
        QCOMPARE(player->audioOutput()->volume(), 0.5f);

        engine.setVolume(0.2f);
        QCOMPARE(player->audioOutput()->volume(), 0.2f);
    }

    // A looping background is silent, as before #506. At volume 0, the default, the player gets no
    // audio output at all.
    void atZeroVolumeThePlayerHasNoAudioOutput()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(kClip);
        QVERIFY(!fakePlayer()->audioOutput());
    }

    // With no audio device, as on a Mac whose only output was unplugged, the video plays silently.
    void withNoAudioDeviceTheVideoPlaysSilently()
    {
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setAudioDevice(QAudioDevice());
        engine.setVolume(1);
        engine.setSource(kClip);
        FakePlayer *player = fakePlayer();
        QVERIFY(!player->audioOutput());
        player->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
    }

    // Unplugging the audio device mid-video, or plugging one in, changes only the sound. The video
    // plays on without a restart.
    void anAudioDeviceChangeNeverStallsTheVideo()
    {
        const QAudioDevice device = QMediaDevices::defaultAudioOutput();
        if (device.isNull())
            QSKIP("no audio output device");
        VideoEngine engine(fakeBackend());
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setVolume(1);
        engine.setSource(kClip);
        QPointer<FakePlayer> player = fakePlayer();
        player->deliverFrame();
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));

        engine.setAudioDevice(QAudioDevice());
        QVERIFY(!player->audioOutput());
        engine.setAudioDevice(device);
        QVERIFY(player->audioOutput());
        QCOMPARE(player->audioOutput()->device(), device);
        QVERIFY(player);   // the same player throughout
        QVERIFY(player->isPlaying());
        QCOMPARE(engine.restartCount(), 0);
        QCOMPARE(engine.status(), QStringLiteral("Playing"));
    }

    // Deleting a QMediaPlayer just after it stops could deadlock AVFoundation with the GUI thread
    // (#548). So deleting the app's player unloads the Qt player immediately, and the Qt player
    // releases everything its owner gave it. The Qt player itself is deleted later. This test needs
    // no frames or displays.
    void deletingTheAppsPlayerUnloadsTheQtPlayerButKeepsItForNow()
    {
        auto *player = new QtVideoPlayer;
        const QPointer<QMediaPlayer> qtPlayer = player->findChild<QMediaPlayer *>();
        QVERIFY(qtPlayer);
        QVideoSink sink;
        QAudioOutput audio;
        player->setVideoSink(&sink);
        player->setAudioOutput(&audio);
        player->setSource(kClip);
        player->play();

        delete player;
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(qtPlayer);   // not deleted on the next pass of the event loop either
        QVERIFY(!qtPlayer->parent());
        QCOMPARE(qtPlayer->playbackState(), QMediaPlayer::StoppedState);
        QVERIFY(qtPlayer->source().isEmpty());
        QCOMPARE(qtPlayer->videoSink(), nullptr);
        QCOMPARE(qtPlayer->audioOutput(), nullptr);
    }

    // AVFoundation reports a file it can't open. This test needs no frames, so it doesn't depend on
    // the displays.
    void aMissingFileIsReportedNotFatal()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(QUrl::fromLocalFile(m_dir.filePath("missing.mp4")));
        // The player's error, not the watchdog's stall alert that follows when nothing plays.
        QTRY_VERIFY_WITH_TIMEOUT(engine.alert().startsWith(QStringLiteral("Background video can't play")), 30000);
    }

    // The only playback test through AVFoundation. A real clip reaches every output and plays past
    // its end with the sound up, although the clip has no audio track (#506). Set to play once, it
    // then ends (#495). It has no timing checks beyond a generous bound, so a loaded Mac can't fail
    // it. It doesn't check restartCount, because through AVFoundation a decode gap over 1 s is a
    // real restart. The FakePlayer tests cover how the engine handles a restart.
    void aRealClipPlaysThroughAVFoundation()
    {
        if (m_clip.isEmpty())
            QSKIP("ffmpeg not found; can't make a test clip");
        if (!avfoundationtest::wakeDisplays(m_awake))   // they stay awake until the tests finish
            QSKIP("every display is asleep, and AVFoundation decodes no frames until one wakes (#459)");

        VideoEngine engine;   // the app's backend
        QVideoSink a, b;
        auto framesA = countFrames(&a), framesB = countFrames(&b);
        engine.addTarget(&a);
        engine.addTarget(&b);
        engine.setVolume(1);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_VERIFY_WITH_TIMEOUT(*framesA > 90 && *framesB > 90, 60000);   // the clip has 60
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);

        // A restart under load ends too: the new player plays once as well.
        QSignalSpy ended(&engine, &VideoEngine::ended);
        engine.setPlayOnce(true);
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 20000);
        qInfo() << "restarts:" << engine.restartCount();
    }

private:
    VideoEngine::Backend fakeBackend()
    {
        VideoEngine::Backend backend;
        backend.makePlayer = [this](QObject *parent) {
            auto *player = new FakePlayer(parent);
            m_player = player;
            return player;
        };
        backend.clock = [this] { return m_nowNs.load(); };
        backend.followsDisplaySleep = false;
        return backend;
    }

    // Moves the engine's clock. The watchdog reads the new time at its next check.
    void advance(std::chrono::nanoseconds by) { m_nowNs += by.count(); }

    // The engine's player, or null while the engine has none.
    FakePlayer *fakePlayer() const { return m_player.data(); }

    // A background player that uses the fake video player.
    struct ShownVideo
    {
        const QUuid video = QUuid::createUuid();
        LiveState live;
        QVideoSink slotA, slotB;
        std::unique_ptr<BackgroundPlayer> player;   // goes first
    };

    // Picks a video with `atEnd` as the background. It's on screen once its first frame is delivered.
    std::unique_ptr<ShownVideo> pickVideo(MediaAsset::AtEnd atEnd)
    {
        auto shown = std::make_unique<ShownVideo>();
        shown->live.setMediaCheck([atEnd](const QUuid &) {
            MediaCheck c;
            c.status = MediaStatus::Ok;
            c.kind = MediaAsset::Kind::Video;
            c.atEnd = atEnd;
            c.path = kClip.toLocalFile();
            return c;
        });
        shown->player = std::make_unique<BackgroundPlayer>(
            &shown->live, [this](MediaAsset::Kind) { return std::make_unique<VideoSource>(fakeBackend()); });
        shown->player->addOutput(nullptr, &shown->slotA, &shown->slotB);
        shown->live.setBackground(BackgroundRef::media(shown->video), {});
        return shown;
    }

    // Counted on whichever thread delivers the frame.
    std::shared_ptr<std::atomic<int>> countFrames(QVideoSink *sink)
    {
        auto count = std::make_shared<std::atomic<int>>(0);
        connect(sink, &QVideoSink::videoFrameChanged, this, [count](const QVideoFrame &f) {
            if (f.isValid())
                ++*count;
        }, Qt::DirectConnection);
        return count;
    }

    // Not 0, because the watchdog counts a frame stamped at or after its start as the new player's.
    std::atomic<qint64> m_nowNs{1'000'000'000};
    QPointer<FakePlayer> m_player;   // the last the fake backend made
    QTemporaryDir m_dir;
    QString m_clip;
    DisplaySleepBlocker m_awake;
};

int main(int argc, char *argv[])
{
    // As the app does: AVFoundation on macOS (ADR 0001).
#ifdef Q_OS_MACOS
    qputenv("QT_MEDIA_BACKEND", "darwin");
#endif
    // Every wait in this file is bounded at about 90 s per test function. A test function
    // still running after 120 s is blocked (#459), so this test fails at 120 s instead of at
    // Qt Test's default of 300 s. A run that takes 120 to 300 s used to pass and now fails.
    if (!qEnvironmentVariableIsSet("QTEST_FUNCTION_TIMEOUT"))
        qputenv("QTEST_FUNCTION_TIMEOUT", "120000");
    QGuiApplication app(argc, argv);
    VideoEngineTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_videoengine.moc"
