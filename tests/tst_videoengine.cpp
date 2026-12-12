#include "output/platformdisplay.h"
#include "video/videoengine.h"

#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QMediaPlayer>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVideoFrame>
#include <QtTest>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>

#ifdef Q_OS_MACOS
#include <IOKit/pwr_mgt/IOPMLib.h>
#endif

// #459: under load, the wake test once ran into Qt Test's 300 s function timeout. Every wait
// in it is bounded, so the GUI thread must have been blocked, but Qt Test prints no stack on
// macOS and the cause was never found. A test function that runs this long gets a `sample`
// of the process in the log and in a file that the next run doesn't overwrite, then fails.
class HangReporter
{
public:
    explicit HangReporter(std::chrono::seconds limit) : m_limit(limit), m_thread([this] { run(); }) {}
    ~HangReporter()
    {
        {
            std::lock_guard lock(m_mutex);
            m_quit = true;
        }
        m_changed.notify_one();
        m_thread.join();
    }

    void arm(const QString &function)
    {
        // Built here, on the GUI thread: the reporter calls nothing in Qt but qFatal.
        const QString file = QDir::temp().filePath(QStringLiteral("tst_videoengine-hang-%1.txt")
                                                       .arg(QCoreApplication::applicationPid()));
        std::lock_guard lock(m_mutex);
        ++m_generation;
        m_armed = true;
        m_deadline = std::chrono::steady_clock::now() + m_limit;
        m_function = function.toStdString();
        m_pid = std::to_string(QCoreApplication::applicationPid());
        m_sampleFile = QDir::toNativeSeparators(file).toStdString();
        m_changed.notify_one();
    }

    void disarm()
    {
        std::lock_guard lock(m_mutex);
        ++m_generation;
        m_armed = false;
        m_changed.notify_one();
    }

private:
    void run()
    {
        std::unique_lock lock(m_mutex);
        for (;;) {
            m_changed.wait(lock, [this] { return m_quit || m_armed; });
            if (m_quit)
                return;
            const int armed = m_generation;
            if (!m_changed.wait_until(lock, m_deadline, [&] { return m_quit || m_generation != armed; }))
                report();
        }
    }

    [[noreturn]] void report()
    {
        std::fprintf(stderr, "%s has run for %lld s; the GUI thread is probably blocked (#459).\n",
                     m_function.c_str(), static_cast<long long>(m_limit.count()));
#ifdef Q_OS_MACOS
        // Only our own pid and a temp path go into the command.
        const std::string command = "/usr/bin/sample " + m_pid + " 5 -file '" + m_sampleFile
                                    + "' > /dev/null 2>&1 && cat '" + m_sampleFile + "' >&2";
        if (std::system(command.c_str()) == 0)
            std::fprintf(stderr, "The sample above is also in %s\n", m_sampleFile.c_str());
        else
            std::fprintf(stderr, "sample failed; attach with `lldb -p %s` and run `bt all`\n", m_pid.c_str());
#endif
        std::fflush(stderr);
        qFatal("%s blocked for over %lld s (#459)", m_function.c_str(), static_cast<long long>(m_limit.count()));
    }

    const std::chrono::seconds m_limit;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    bool m_quit = false;
    bool m_armed = false;
    int m_generation = 0;
    std::chrono::steady_clock::time_point m_deadline;
    std::string m_function;
    std::string m_pid;
    std::string m_sampleFile;
    std::thread m_thread;   // last, so it starts after everything it reads
};

// Plays a real clip through the engine. The clip is synthetic (ffmpeg's test pattern),
// generated here so no media lives in the repo; without ffmpeg these tests skip.
class VideoEngineTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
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
    }

    // The longest test function waits at most about 35 s; 120 s is well past that and
    // still reports before Qt Test's 300 s timeout aborts with nothing to go on.
    void init() { m_hangReporter.arm(QString::fromLatin1(QTest::currentTestFunction())); }
    void cleanup() { m_hangReporter.disarm(); }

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
    DisplaySleepBlocker m_awake;
    HangReporter m_hangReporter{std::chrono::seconds(120)};
};

int main(int argc, char *argv[])
{
    // As the app does: AVFoundation on macOS (ADR 0001).
#ifdef Q_OS_MACOS
    qputenv("QT_MEDIA_BACKEND", "darwin");
#endif
    QGuiApplication app(argc, argv);
    VideoEngineTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_videoengine.moc"
