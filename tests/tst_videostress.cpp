// Replaces the background video's player over and over through AVFoundation, as background changes,
// watchdog restarts and display wakes do, and fails if the GUI thread stops responding (#548). Under
// load, AVFoundation could deadlock with the GUI thread while a player was being torn down.
//
// It takes minutes and needs a Mac with its displays awake, so it runs only when asked:
//   VISUALIS_VIDEO_STRESS=1 ctest --preset debug-tests -R tst_videostress --output-on-failure
// Optional settings:
//   VISUALIS_VIDEO_STRESS_SECONDS   how long to run (default 120)
//   VISUALIS_VIDEO_STRESS_LOAD      threads that keep the CPU busy meanwhile (default 0)
//   VISUALIS_VIDEO_STRESS_SEED      repeats a run's sequence of operations (printed at the start)

#include "output/platformdisplay.h"
#include "video/videoengine.h"

#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QProcess>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtTest>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <thread>
#include <vector>

#ifdef Q_OS_MACOS
#include <IOKit/pwr_mgt/IOPMLib.h>
#endif

using namespace std::chrono;
using namespace std::chrono_literals;

namespace {

int envInt(const char *name, int fallback)
{
    bool ok = false;
    const int value = qEnvironmentVariableIntValue(name, &ok);
    return ok ? value : fallback;
}

// Fails the run when the GUI thread stops turning its event loop. A timer on the GUI thread beats;
// a watcher thread samples the process and exits if the beat stops for longer than `limit`. That
// bounds a hang well below Qt Test's function timeout, and the sample shows where each thread is.
class HangDetector
{
public:
    explicit HangDetector(seconds limit)
        : m_limit(limit)
    {
        beat();
        QObject::connect(&m_timer, &QTimer::timeout, &m_timer, [this] { beat(); });
        m_timer.start(50);
        m_watcher = std::thread([this] { watch(); });
    }
    ~HangDetector()
    {
        m_stop = true;
        m_watcher.join();
    }

    // What the GUI thread is doing, for the report.
    void setStep(const char *step, int iteration)
    {
        m_step = step;
        m_iteration = iteration;
    }

private:
    static qint64 nowMs() { return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count(); }
    void beat() { m_lastBeatMs = nowMs(); }

    void watch()
    {
        while (!m_stop) {
            std::this_thread::sleep_for(200ms);
            const qint64 silentMs = nowMs() - m_lastBeatMs;
            if (silentMs < duration_cast<milliseconds>(m_limit).count())
                continue;
            const qint64 pid = QCoreApplication::applicationPid();
            const QByteArray file =
                QDir::temp().filePath(QStringLiteral("tst_videostress-hang-%1.txt").arg(pid)).toLocal8Bit();
            std::fprintf(stderr, "HANG: the GUI thread has not responded for %lld ms, in step '%s' of iteration %d; "
                                 "sampling the process to %s\n",
                         silentMs, m_step.load(), m_iteration.load(), file.constData());
            std::fflush(stderr);
#ifdef Q_OS_MACOS
            const QByteArray command = "/usr/bin/sample " + QByteArray::number(pid) + " 3 -file " + file + " >/dev/null 2>&1";
            if (std::system(command.constData()) == 0)
                std::fprintf(stderr, "sample written to %s\n", file.constData());
#endif
            std::fflush(stderr);
            std::_Exit(2);
        }
    }

    const seconds m_limit;
    QTimer m_timer;
    std::thread m_watcher;
    std::atomic<qint64> m_lastBeatMs{0};
    std::atomic<bool> m_stop{false};
    std::atomic<const char *> m_step{"start"};
    std::atomic<int> m_iteration{0};
};

// Threads that keep every core busy, as parallel builds and test runs did when the hang was seen.
class CpuLoad
{
public:
    explicit CpuLoad(int threads)
    {
        for (int i = 0; i < threads; ++i)
            m_threads.emplace_back([this] {
                volatile quint64 x = 0;
                while (!m_stop)
                    x = x + 1;
            });
    }
    ~CpuLoad()
    {
        m_stop = true;
        for (std::thread &t : m_threads)
            t.join();
    }

private:
    std::atomic<bool> m_stop{false};
    std::vector<std::thread> m_threads;
};

class VideoStressTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        if (!qEnvironmentVariableIsSet("VISUALIS_VIDEO_STRESS"))
            QSKIP("opt-in: set VISUALIS_VIDEO_STRESS=1 to run (#548)");
#ifndef Q_OS_MACOS
        QSKIP("the stress test is for AVFoundation");
#endif
        const QString ffmpeg = QStandardPaths::findExecutable("ffmpeg");
        if (ffmpeg.isEmpty())
            QSKIP("ffmpeg not found; can't make the test clips");
        // The engine logs every switch, and Qt Test prints nothing after 2000 messages, which would
        // hide the summary and a hang report.
        QLoggingCategory::setFilterRules(QStringLiteral("visualis.video.info=false"));
        QVERIFY(m_dir.isValid());
        // Two synthetic clips, so a switch always loads a different file. 720p, so the decoder is busy.
        const QStringList patterns{"testsrc", "testsrc2"};
        for (const QString &pattern : patterns) {
            const QString clip = m_dir.filePath(pattern + ".mp4");
            QProcess p;
            p.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", pattern + "=size=1280x720:rate=30:duration=4",
                             "-c:v", "libx264", "-pix_fmt", "yuv420p", clip});
            QVERIFY(p.waitForFinished(60000));
            QCOMPARE(p.exitCode(), 0);
            m_clips.append(QUrl::fromLocalFile(clip));
        }
#ifdef Q_OS_MACOS
        IOPMAssertionID activity = kIOPMNullAssertionID;
        IOPMAssertionDeclareUserActivity(CFSTR("Visualis video stress test"), kIOPMUserActiveLocal, &activity);
        m_awake.setActive(true);
        QTest::qWait(1500);   // displays take a moment to come back
#endif
        if (DisplaySleepWatcher().displaysAsleep())
            QSKIP("every display is asleep, and AVFoundation decodes no frames until one wakes");
    }

    // Each iteration does what the app does to the player: a new background, the same background
    // picked again (cleared, then set), a display wake, or a new engine. Then it lets the video play
    // for a random moment, so the next teardown lands at a different point of decoding.
    void replacingThePlayerNeverBlocksTheGuiThread()
    {
        const seconds budget{envInt("VISUALIS_VIDEO_STRESS_SECONDS", 120)};
        const int load = envInt("VISUALIS_VIDEO_STRESS_LOAD", 0);
        const quint32 seed = quint32(envInt("VISUALIS_VIDEO_STRESS_SEED", int(QRandomGenerator::global()->generate() & 0x7fffffff)));
        qInfo("seed %u, %lld s, %d load threads", seed, qint64(budget.count()), load);
        QRandomGenerator random(seed);

        HangDetector hang(15s);
        CpuLoad cpu(load);
        QVideoSink sink;
        auto frames = std::make_shared<std::atomic<int>>(0);
        connect(&sink, &QVideoSink::videoFrameChanged, this, [frames](const QVideoFrame &f) {
            if (f.isValid())
                ++*frames;
        }, Qt::DirectConnection);

        auto engine = std::make_unique<VideoEngine>();
        engine->addTarget(&sink);
        int clip = 0;
        engine->setSource(m_clips[clip]);

        QElapsedTimer elapsed;
        elapsed.start();
        int iteration = 0, waited = 0, firstFrames = 0;
        while (elapsed.durationElapsed() < budget) {
            ++iteration;
            const int before = frames->load();
            switch (random.bounded(4)) {
            case 0:
                hang.setStep("new background", iteration);
                clip = 1 - clip;
                engine->setSource(m_clips[clip]);
                break;
            case 1:
                hang.setStep("same background again", iteration);
                engine->setSource({});
                engine->setSource(m_clips[clip]);
                break;
            case 2:
                hang.setStep("display wake", iteration);
                engine->setDisplaysAsleep(true);
                engine->setDisplaysAsleep(false);
                break;
            case 3:
                hang.setStep("new engine", iteration);
                engine->removeTarget(&sink);
                engine.reset();
                engine = std::make_unique<VideoEngine>();
                engine->addTarget(&sink);
                engine->setSource(m_clips[clip]);
                break;
            }
            hang.setStep("playing", iteration);
            // A third of the time, the next teardown comes while the player is still loading, as
            // when the operator clicks through backgrounds.
            if (random.bounded(3) == 0) {
                QTest::qWait(int(random.bounded(500)));
                continue;
            }
            // Not a failure if a loaded Mac is slow to show the first frame; the hang detector is
            // the check.
            ++waited;
            if (QTest::qWaitFor([&] { return frames->load() > before; }, 10000))
                ++firstFrames;
            QTest::qWait(int(random.bounded(300)));
        }
        hang.setStep("teardown", iteration);
        engine->removeTarget(&sink);
        engine.reset();
        qInfo("%d iterations; %d of the %d that waited for a frame got one", iteration, firstFrames, waited);
        QVERIFY2(firstFrames > waited / 2, "most iterations should play; are the displays awake?");
    }

private:
    QTemporaryDir m_dir;
    QList<QUrl> m_clips;
    DisplaySleepBlocker m_awake;
};

} // namespace

int main(int argc, char *argv[])
{
    // As the app does: AVFoundation on macOS (ADR 0001).
#ifdef Q_OS_MACOS
    qputenv("QT_MEDIA_BACKEND", "darwin");
#endif
    // The hang detector bounds a hang; this only has to outlast a long run.
    if (!qEnvironmentVariableIsSet("QTEST_FUNCTION_TIMEOUT"))
        qputenv("QTEST_FUNCTION_TIMEOUT", "3600000");
    QGuiApplication app(argc, argv);
    VideoStressTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_videostress.moc"
