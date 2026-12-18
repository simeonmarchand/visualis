#include "background/backgroundsource.h"
#include "output/platformdisplay.h"
#include "video/videoengine.h"

#include <QAudioOutput>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVideoFrame>
#include <QtTest>

#include <atomic>
#include <cstdio>

#ifdef Q_OS_MACOS
#include <IOKit/pwr_mgt/IOPMLib.h>
#endif

// #459 is the issue for this. Under load, the wake test once hit Qt Test's function timeout.
// Every wait in that test is bounded, so something blocked the GUI thread. On macOS, Qt Test
// prints no stack, and nobody found the cause. On any fatal error, including that timeout,
// this handler samples the process. It writes the sample to the log and to a file that the
// next run doesn't overwrite.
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
        const QString file = QDir::temp().filePath(QStringLiteral("tst_videoengine-fatal-%1.txt").arg(pid));
        QProcess sample;
        sample.setProcessChannelMode(QProcess::ForwardedChannels);
        sample.start(QStringLiteral("/usr/bin/sample"),
                     {QString::number(pid), QStringLiteral("5"), QStringLiteral("-file"), file});
        // Bounded, so a stuck sample can't stop the fatal error from ending the test.
        const bool finished = sample.waitForFinished(60000);
        if (!finished)
            sample.kill();
        QFile output(file);
        if (finished && sample.exitCode() == 0 && output.open(QIODevice::ReadOnly))
            std::fprintf(stderr, "%s\nThe sample above is also in %s\n", output.readAll().constData(),
                         qPrintable(file));
        else
            std::fprintf(stderr, "sample failed; attach with `lldb -p %lld` and run `bt all`\n", pid);
    }
#endif
    if (QtMessageHandler forward = qtTestMessageHandler.load())
        forward(type, context, message);
}

// Plays a real clip through the engine. The clip is synthetic (ffmpeg's test pattern),
// generated here so no media lives in the repo; without ffmpeg these tests skip.
class VideoEngineTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Install this handler here, not in main. qExec installs Qt Test's handler, and this
        // handler forwards to it.
        qtTestMessageHandler = qInstallMessageHandler(sampleOnFatal);
        // AVFoundation delivers no frames while every display is asleep, which made these
        // tests fail on an unattended Mac. Wake the displays as a key press would, and keep
        // them awake until the tests finish.
#ifdef Q_OS_MACOS
        IOPMAssertionID activity = kIOPMNullAssertionID;
        IOPMAssertionDeclareUserActivity(CFSTR("Visualis video engine tests"), kIOPMUserActiveLocal, &activity);
        m_awake.setActive(true);
        QTest::qWait(1500);   // displays take a moment to come back
#endif
        const QString ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty())
            QSKIP("ffmpeg not found; can't make a test clip");
        QVERIFY(m_dir.isValid());
        m_clip = m_dir.filePath("pattern.mp4");
        // 2 s at 30 fps, so the playback tests cross loop points.
        QProcess p;
        p.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", "testsrc=size=320x180:rate=30:duration=2",
                         "-c:v", "libx264", "-pix_fmt", "yuv420p", m_clip});
        QVERIFY(p.waitForFinished(30000));
        QCOMPARE(p.exitCode(), 0);
        // The same with an audio track of silence (#506), so the tests make no sound.
        m_audioClip = m_dir.filePath("pattern-audio.mp4");
        p.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", "testsrc=size=320x180:rate=30:duration=2",
                         "-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo", "-shortest",
                         "-c:v", "libx264", "-pix_fmt", "yuv420p", "-c:a", "aac", m_audioClip});
        QVERIFY(p.waitForFinished(30000));
        QCOMPARE(p.exitCode(), 0);
    }

    void playsIntoEveryTarget()
    {
        VideoEngine engine;
        QVideoSink a, b;
        auto framesA = countFrames(&a), framesB = countFrames(&b);
        engine.addTarget(&a);
        engine.addTarget(&b);
        QCOMPARE(engine.status(), QStringLiteral("No background"));
        QSignalSpy playing(&engine, &VideoEngine::playing);

        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        QCOMPARE(playing.count(), 1);   // the background player swaps a video in on this (#98)
        QTRY_VERIFY(*framesA > 10 && *framesB > 10);
    }

    // A stage picture box's background view takes its sinks out before they're destroyed (#392),
    // so the decoder thread never delivers to a sink that's being torn down.
    void aRemovedTargetGetsNoMoreFrames()
    {
        VideoEngine engine;
        QVideoSink kept, removed;
        auto framesKept = countFrames(&kept), framesRemoved = countFrames(&removed);
        engine.addTarget(&kept);
        engine.addTarget(&removed);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_VERIFY_WITH_TIMEOUT(*framesRemoved > 2, 10000);

        engine.removeTarget(&removed);
        const int atRemoval = *framesRemoved, keptAtRemoval = *framesKept;
        QTRY_VERIFY(*framesKept > keptAtRemoval + 5);
        QCOMPARE(*framesRemoved, atRemoval);
    }

    // A view added after a frame, such as a stage picture box while the video is paused (#361),
    // shows that frame at once rather than black until the next one (#392).
    void aTargetAddedLateGetsTheLastFrame()
    {
        VideoEngine engine;
        QVideoSink first;
        engine.addTarget(&first);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        engine.setPaused(true);
        QTest::qWait(200);   // a frame already decoded may still land

        QVideoSink late;
        engine.addTarget(&late);
        QVERIFY(late.videoFrame().isValid());
        QCOMPARE(late.videoFrame().startTime(), first.videoFrame().startTime());

        engine.setSource({});   // and a new source doesn't hand out the old picture
        QVideoSink afterClear;
        engine.addTarget(&afterClear);
        QVERIFY(!afterClear.videoFrame().isValid());
    }

    void loopingDoesNotTripTheWatchdog()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        QTest::qWait(4500);   // at least two loop points
        QCOMPARE(engine.restartCount(), 0);
        QCOMPARE(engine.status(), QStringLiteral("Playing"));
        QVERIFY(engine.alert().isEmpty());
    }

    // Soak finding 9: the decoder stopped delivering for seconds. Pausing it does the same.
    void aStalledPlayerIsRestartedAndTheOperatorTold()
    {
        VideoEngine engine;
        QVideoSink sink;
        auto frames = countFrames(&sink);
        engine.addTarget(&sink);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);

        // A QPointer, not a raw pointer: the replacement is often allocated at the address the
        // stalled player was freed from, so comparing addresses could see "the same player"
        // (#87). The guard clears when that player is destroyed.
        QPointer<QMediaPlayer> stalled = engine.findChild<QMediaPlayer *>();
        QVERIFY(stalled);
        stalled->pause();
        QTRY_COMPARE_WITH_TIMEOUT(engine.restartCount(), 1, 3000);
        QVERIFY(!engine.alert().isEmpty());

        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        const int before = *frames;
        QTRY_VERIFY(*frames > before + 10);
        QVERIFY(stalled.isNull());                     // the stalled player was destroyed...
        QVERIFY(engine.findChild<QMediaPlayer *>());   // ...and a new one is playing
    }

    // #61: AVFoundation delivers nothing while every display sleeps (pausing stands in for
    // that). That is not a failure. Waking must restart the player at once, not at the
    // next backed-off restart. The test checks "at once" without a clock. The player must
    // be loading again when setDisplaysAsleep(false) returns. The decoder's first frame
    // isn't held to 1 s, because on a loaded Mac it took over 1.5 s (#332). Its only bound
    // is the watchdog's 5 s first-frame limit: a slower frame counts as a restart, and the
    // restartCount check fails.
    void sleepingDisplaysAreNotAFailureAndWakeResumesAtOnce()
    {
        VideoEngine engine;
        QVideoSink sink;
        auto frames = countFrames(&sink);
        engine.addTarget(&sink);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);

        engine.setDisplaysAsleep(true);
        auto *player = engine.findChild<QMediaPlayer *>();
        QVERIFY(player);
        player->pause();
        QTRY_VERIFY_WITH_TIMEOUT(!engine.findChild<QMediaPlayer *>(), 3000);   // the watchdog gave up on it
        QTest::qWait(1500);   // no restarts while asleep, so the backoff never grows
        QCOMPARE(engine.restartCount(), 0);
        QVERIFY(engine.alert().isEmpty());
        QCOMPARE(engine.status(), QStringLiteral("Paused while the displays sleep"));
        QVERIFY(!engine.findChild<QMediaPlayer *>());
        QVERIFY(sink.videoFrame().isValid());   // outputs keep the last frame

        const int before = *frames;
        QElapsedTimer sinceWake;
        sinceWake.start();
        engine.setDisplaysAsleep(false);
        QCOMPARE(engine.status(), QStringLiteral("Loading"));   // restarted, not waiting on a timer
        QVERIFY(engine.findChild<QMediaPlayer *>());
        QTRY_VERIFY2_WITH_TIMEOUT(*frames > before, "no frame after wake", 10000);
        qInfo() << "first frame" << sinceWake.elapsed() << "ms after wake";
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        QCOMPARE(engine.restartCount(), 0);
        QVERIFY(engine.alert().isEmpty());
    }

    void clearingTheSourceStopsAndBlanksTheOutputs()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);

        engine.setSource({});
        QCOMPARE(engine.status(), QStringLiteral("No background"));
        QVERIFY(!engine.findChild<QMediaPlayer *>());
        QVERIFY(!sink.videoFrame().isValid());
        QTest::qWait(1500);
        QCOMPARE(engine.restartCount(), 0);   // stopping on purpose isn't a stall
    }

    // #361: a paused background keeps its frame on the outputs and doesn't count as a stall. Play
    // resumes from that frame.
    void pausingHoldsTheFrameWithoutTrippingTheWatchdog()
    {
        VideoEngine engine;
        QVideoSink sink;
        auto frames = countFrames(&sink);
        engine.addTarget(&sink);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);

        engine.setPaused(true);
        QVERIFY(engine.paused());
        QCOMPARE(engine.status(), QStringLiteral("Paused"));
        QTest::qWait(200);   // a frame already decoded may still land
        const qint64 heldUs = sink.videoFrame().startTime();
        QTest::qWait(1500);   // past the watchdog's 1 s
        QCOMPARE(engine.restartCount(), 0);
        QCOMPARE(engine.status(), QStringLiteral("Paused"));
        // The outputs keep the paused frame. A late or repeated frame may arrive, but no later
        // than the next one.
        QVERIFY(sink.videoFrame().isValid());
        QVERIFY2(qAbs(sink.videoFrame().startTime() - heldUs) <= 40'000,
                 qPrintable(QStringLiteral("%1 then %2").arg(heldUs).arg(sink.videoFrame().startTime())));

        const int before = *frames;
        engine.setPaused(false);
        QTRY_VERIFY_WITH_TIMEOUT(*frames > before + 5, 5000);
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
        QCOMPARE(engine.restartCount(), 0);
    }

    void seekingMovesThePosition()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(engine.duration(), 2000, 5000);

        engine.setPaused(true);
        engine.seek(1500);
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(engine.position() - 1500) < 100, 5000);
        // Scrubbing while paused shows the frame at the new position.
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(sink.videoFrame().startTime() / 1000 - 1500) < 100, 5000);

        // Waking the displays leaves a paused player alone: a restart would start over at 0.
        engine.setDisplaysAsleep(true);
        engine.setDisplaysAsleep(false);
        QVERIFY(engine.paused());
        QCOMPARE(engine.status(), QStringLiteral("Paused"));
        QVERIFY2(qAbs(engine.position() - 1500) < 100, qPrintable(QString::number(engine.position())));
    }

    // #495: a video set to play once stops on its last frame, and the watchdog doesn't report the
    // end as a stall. Play starts the video over from the beginning.
    void aVideoSetToPlayOnceHoldsItsLastFrameUntilPlayedAgain()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setPlayOnce(true);
        QSignalSpy ended(&engine, &VideoEngine::ended);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);

        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 10000);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        QTest::qWait(200);   // a frame already decoded may still land
        QVERIFY(sink.videoFrame().isValid());
        const qint64 lastUs = sink.videoFrame().startTime();
        QVERIFY2(lastUs > 1'800'000, qPrintable(QString::number(lastUs)));
        QTest::qWait(1500);   // past the watchdog's 1 s
        QCOMPARE(engine.restartCount(), 0);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        QVERIFY(engine.alert().isEmpty());
        QVERIFY(sink.videoFrame().isValid());
        QCOMPARE(sink.videoFrame().startTime(), lastUs);
        QCOMPARE(ended.count(), 1);

        // LiveState::backgroundEnded pauses the layer at the end, which changes nothing on screen.
        engine.setPaused(true);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        // Waking the displays leaves the video on its last frame. A restart would play it again.
        engine.setDisplaysAsleep(true);
        engine.setDisplaysAsleep(false);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        QTest::qWait(300);
        QCOMPARE(sink.videoFrame().startTime(), lastUs);

        engine.setPaused(false);
        QTRY_VERIFY_WITH_TIMEOUT(sink.videoFrame().startTime() < 1'000'000, 5000);
        QTRY_COMPARE(engine.status(), QStringLiteral("Playing"));
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 2, 10000);   // and plays once again
        QCOMPARE(engine.restartCount(), 0);
    }

    // #495: to the background player, a video that played once to its end is paused. A refused
    // pick puts the old background back with the source's paused state, so the transport then
    // offers Play, and Play starts the video over.
    void anEndedVideoSourceCountsAsPaused()
    {
        VideoSource source;
        QVideoSink sink;
        source.addTarget(&sink);
        source.setPlayOnce(true);
        QSignalSpy ended(&source, &BackgroundSource::ended);
        source.load(m_clip);
        QTRY_COMPARE_WITH_TIMEOUT(source.status(), QStringLiteral("Playing"), 10000);
        QVERIFY(!source.paused());

        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 10000);
        QVERIFY(source.paused());

        source.setPaused(true);    // the layer, put back paused
        source.setPaused(false);   // Play
        QTRY_COMPARE(source.status(), QStringLiteral("Playing"));
        QVERIFY(!source.paused());
    }

    // #495: a video that ended while the layer had moved on is still unpaused. Picking it again
    // asks it to play, and that starts it over rather than leaving Pause over its last frame.
    void playingAnEndedVideoThatWasNeverPausedStartsItOver()
    {
        VideoSource source;
        QVideoSink sink;
        source.addTarget(&sink);
        source.setPlayOnce(true);
        QSignalSpy ended(&source, &BackgroundSource::ended);
        source.load(m_clip);
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 10000);
        QCOMPARE(source.status(), QStringLiteral("Ended"));

        source.setPaused(false);
        QTRY_COMPARE(source.status(), QStringLiteral("Playing"));
        QTRY_VERIFY_WITH_TIMEOUT(sink.videoFrame().isValid() && sink.videoFrame().startTime() < 1'000'000, 5000);
        QVERIFY(!source.paused());
    }

    // #495: a changed end action applies to the playing video at once, without a restart.
    void switchingToPlayOnceEndsThePassInProgress()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        QSignalSpy ended(&engine, &VideoEngine::ended);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        QTest::qWait(2500);   // past a loop point

        engine.setPlayOnce(true);
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 5000);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        QCOMPARE(engine.restartCount(), 0);

        // After a switch back to looping, Play starts the video over, and it keeps playing past the
        // end.
        engine.setPlayOnce(false);
        QCOMPARE(engine.status(), QStringLiteral("Ended"));
        engine.setPaused(true);
        engine.setPaused(false);
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 5000);
        QTest::qWait(3000);   // past the end of the clip
        QCOMPARE(ended.count(), 1);
        QCOMPARE(engine.status(), QStringLiteral("Playing"));
    }

    // #495: scrubbing an ended video shows the frame at the new position, paused, and Play
    // continues from that frame.
    void scrubbingAnEndedVideoPausesItThere()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setPlayOnce(true);
        QSignalSpy ended(&engine, &VideoEngine::ended);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 15000);
        engine.setPaused(true);

        engine.seek(500);
        QCOMPARE(engine.status(), QStringLiteral("Paused"));
        QTRY_VERIFY_WITH_TIMEOUT(qAbs(sink.videoFrame().startTime() / 1000 - 500) < 100, 5000);
        engine.setPaused(false);
        QTRY_VERIFY_WITH_TIMEOUT(sink.videoFrame().startTime() / 1000 > 700, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 2, 10000);
    }

    void aNewSourceStartsPlaying()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        engine.setPaused(true);

        engine.setSource({});
        QVERIFY(!engine.paused());
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
    }

    // #506: a video plays its sound once the volume is above 0. The player gets an audio output on
    // the default device, at that volume.
    void aVolumeAboveZeroPlaysTheAudioTrack()
    {
        const QAudioDevice device = QMediaDevices::defaultAudioOutput();
        if (device.isNull())
            QSKIP("no audio output device");
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setVolume(0.5f);
        engine.setSource(QUrl::fromLocalFile(m_audioClip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        auto *player = engine.findChild<QMediaPlayer *>();
        QVERIFY(player && player->audioOutput());
        QCOMPARE(player->audioOutput()->device(), device);
        QCOMPARE(player->audioOutput()->volume(), 0.5f);

        engine.setVolume(0.2f);
        QCOMPARE(player->audioOutput()->volume(), 0.2f);
    }

    // A looping background is silent, as before #506. At volume 0, the default, the player gets no
    // audio output at all.
    void atZeroVolumeThePlayerHasNoAudioOutput()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(QUrl::fromLocalFile(m_audioClip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        auto *player = engine.findChild<QMediaPlayer *>();
        QVERIFY(player);
        QVERIFY(!player->audioOutput());
    }

    // With no audio device, as on a Mac whose only output was unplugged, the video plays silently.
    void withNoAudioDeviceTheVideoPlaysSilently()
    {
        VideoEngine engine;
        QVideoSink sink;
        auto frames = countFrames(&sink);
        engine.addTarget(&sink);
        engine.setAudioDevice(QAudioDevice());
        engine.setVolume(1);
        engine.setSource(QUrl::fromLocalFile(m_audioClip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        QVERIFY(!engine.findChild<QMediaPlayer *>()->audioOutput());
        QTRY_VERIFY(*frames > 10);
    }

    // Unplugging the audio device mid-video, or plugging one in, changes only the sound. The video
    // plays on without a restart.
    void anAudioDeviceChangeNeverStallsTheVideo()
    {
        const QAudioDevice device = QMediaDevices::defaultAudioOutput();
        if (device.isNull())
            QSKIP("no audio output device");
        VideoEngine engine;
        QVideoSink sink;
        auto frames = countFrames(&sink);
        engine.addTarget(&sink);
        engine.setVolume(1);
        engine.setSource(QUrl::fromLocalFile(m_audioClip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        QPointer<QMediaPlayer> player = engine.findChild<QMediaPlayer *>();

        engine.setAudioDevice(QAudioDevice());
        QVERIFY(!player->audioOutput());
        int before = *frames;
        QTRY_VERIFY(*frames > before + 10);

        engine.setAudioDevice(device);
        QVERIFY(player->audioOutput());
        QCOMPARE(player->audioOutput()->device(), device);
        before = *frames;
        QTRY_VERIFY(*frames > before + 10);
        QVERIFY(player);   // the same player throughout
        QCOMPARE(engine.restartCount(), 0);
        QCOMPARE(engine.status(), QStringLiteral("Playing"));
    }

    // A video with no audio track plays with the sound up, and loops as before.
    void aVideoWithNoAudioTrackPlaysWithTheSoundUp()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setVolume(1);
        engine.setSource(QUrl::fromLocalFile(m_clip));
        QTRY_COMPARE_WITH_TIMEOUT(engine.status(), QStringLiteral("Playing"), 10000);
        QTest::qWait(2500);   // past a loop point
        QCOMPARE(engine.restartCount(), 0);
        QCOMPARE(engine.status(), QStringLiteral("Playing"));
    }

    void aMissingFileIsReportedNotFatal()
    {
        VideoEngine engine;
        QVideoSink sink;
        engine.addTarget(&sink);
        engine.setSource(QUrl::fromLocalFile(m_dir.filePath("missing.mp4")));
        QTRY_VERIFY_WITH_TIMEOUT(!engine.alert().isEmpty(), 10000);
    }

private:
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

    QTemporaryDir m_dir;
    QString m_clip;
    QString m_audioClip;
    DisplaySleepBlocker m_awake;
};

int main(int argc, char *argv[])
{
    // As the app does: AVFoundation on macOS (ADR 0001).
#ifdef Q_OS_MACOS
    qputenv("QT_MEDIA_BACKEND", "darwin");
#endif
    // Every wait in this file is bounded at about 35 s per test function. A test function
    // still running after 120 s is blocked (#459), so this test fails at 120 s instead of at
    // Qt Test's default of 300 s. A run that takes 120 to 300 s used to pass and now fails.
    if (!qEnvironmentVariableIsSet("QTEST_FUNCTION_TIMEOUT"))
        qputenv("QTEST_FUNCTION_TIMEOUT", "120000");
    QGuiApplication app(argc, argv);
    VideoEngineTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_videoengine.moc"
