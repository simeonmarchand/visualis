#pragma once

// For the tests that play video through AVFoundation: tst_videoengine and tst_videostress.

#include "output/platformdisplay.h"

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QSize>
#include <QStandardPaths>
#include <QString>
#include <QTest>

#include <cstdio>

#ifdef Q_OS_MACOS
#include <IOKit/pwr_mgt/IOPMLib.h>
#endif

namespace avfoundationtest {

// Writes a 30 fps H.264 clip of one of ffmpeg's test sources, testsrc or testsrc2, to `path`, so
// the repo holds no media files. Returns false when ffmpeg is missing or fails.
inline bool makeTestClip(const QString &path, const QString &pattern, QSize size, int seconds)
{
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return false;
    const QString source = QStringLiteral("%1=size=%2x%3:rate=30:duration=%4")
                               .arg(pattern).arg(size.width()).arg(size.height()).arg(seconds);
    QProcess p;
    p.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", source, "-c:v", "libx264", "-pix_fmt", "yuv420p", path});
    return p.waitForFinished(60000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

// Wakes the displays as a key press would, and keeps them awake while `awake` is active.
// AVFoundation decodes no frames while every display sleeps. Returns whether a display is awake,
// because the declaration doesn't wake a locked Mac's displays (#459).
inline bool wakeDisplays(DisplaySleepBlocker &awake)
{
#ifdef Q_OS_MACOS
    IOPMAssertionID activity = kIOPMNullAssertionID;
    IOPMAssertionDeclareUserActivity(CFSTR("Visualis video tests"), kIOPMUserActiveLocal, &activity);
    awake.setActive(true);
    QTest::qWait(1500);   // displays take a moment to come back
#else
    Q_UNUSED(awake);
#endif
    return !DisplaySleepWatcher().displaysAsleep();
}

// Samples this process for `seconds` into `file` with /usr/bin/sample and prints the sample to
// stderr. Use it when a test's GUI thread is stuck. It works from any thread, even while the GUI
// thread is blocked. It has a time limit, so a stuck sample can't block the caller.
inline void sampleProcess(const QString &file, int seconds)
{
#ifdef Q_OS_MACOS
    const qint64 pid = QCoreApplication::applicationPid();
    QProcess sample;
    sample.setProcessChannelMode(QProcess::ForwardedChannels);
    sample.start(QStringLiteral("/usr/bin/sample"),
                 {QString::number(pid), QString::number(seconds), QStringLiteral("-file"), file});
    const bool finished = sample.waitForFinished((seconds + 55) * 1000);
    if (!finished)
        sample.kill();
    QFile output(file);
    if (finished && sample.exitCode() == 0 && output.open(QIODevice::ReadOnly))
        std::fprintf(stderr, "%s\nThe sample above is also in %s\n", output.readAll().constData(), qPrintable(file));
    else
        std::fprintf(stderr, "sample failed; attach with `lldb -p %lld` and run `bt all`\n", pid);
#else
    Q_UNUSED(file);
    Q_UNUSED(seconds);
#endif
}

} // namespace avfoundationtest
