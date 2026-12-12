#include "deck/process.h"
#include "fakesoffice.h"

#include <QElapsedTimer>
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QtTest>

#include <chrono>
#include <thread>

#ifndef Q_OS_WIN
#include <csignal>
#endif

using namespace visualis;

namespace {

// Runs the test binary as a fake soffice in `mode` (fakesoffice.h).
ProgramRun runFake(const QByteArray &mode, ProgramOptions options)
{
    options.environment.insert(fakesoffice::kMode, QString::fromLatin1(mode));
    return runProgram(fakesoffice::self(), {}, options);
}

} // namespace

// Tests runProgram and runForOutput (#342, #343), which run a converter such as soffice and kill
// it when it hangs or the caller cancels. The test binary acts as the converter.
class ProcessTest : public QObject
{
    Q_OBJECT

private slots:
    void cleanup()
    {
        qunsetenv(fakesoffice::kMode);
    }

    void runForOutputReturnsWhatTheProgramPrinted()
    {
        qputenv(fakesoffice::kMode, "print");
        const auto output = runForOutput(fakesoffice::self(), {}, 10000);
        QVERIFY(output);
        QCOMPARE(output->trimmed(), QByteArray("LibreOffice 7.6.4.1 e19e193f88cd"));
    }

    void runForOutputReturnsNothingForAMissingProgram()
    {
        QVERIFY(!runForOutput("/nonexistent/soffice", {"--version"}, 10000));
    }

    // runForOutput kills a hung converter, so a search or conversion always finishes.
    void runForOutputGivesUpOnAProgramThatHangs()
    {
        qputenv(fakesoffice::kMode, "hang");
        QElapsedTimer t;
        t.start();
        QVERIFY(!runForOutput(fakesoffice::self(), {}, 500));
        QVERIFY2(t.elapsed() < 5000, QByteArray::number(t.elapsed()));
    }

    // A broken program that prints without end is stopped before it fills memory.
    void runForOutputGivesUpOnAProgramThatFloodsItsOutput()
    {
        qputenv(fakesoffice::kMode, "flood");
        QElapsedTimer t;
        t.start();
        QVERIFY(!runForOutput(fakesoffice::self(), {}, 60000));
        QVERIFY2(t.elapsed() < 10000, QByteArray::number(t.elapsed()));
    }

    // Quitting during a search must not wait for the timeout.
    void runForOutputStopsWhenCancelled()
    {
        qputenv(fakesoffice::kMode, "hang");
        std::atomic_bool cancel = false;
        std::thread canceller([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            cancel = true;
        });
        QElapsedTimer t;
        t.start();
        const auto output = runForOutput(fakesoffice::self(), {}, 60000, &cancel);
        canceller.join();
        QVERIFY(!output);
        QVERIFY2(t.elapsed() < 5000, QByteArray::number(t.elapsed()));
    }

    // A conversion reports why it failed, so runProgram says how the program ended.
    void runProgramReportsHowTheProgramEnded()
    {
        const ProgramRun printed = runFake("print", {.timeoutMs = 10000});
        QCOMPARE(printed.outcome, ProgramRun::Outcome::Finished);
        QCOMPARE(printed.exitCode, 0);
        QCOMPARE(printed.output.trimmed(), QByteArray("LibreOffice 7.6.4.1 e19e193f88cd"));

        const ProgramRun failed = runFake("fail", {.timeoutMs = 10000, .withErrors = true});
        QCOMPARE(failed.outcome, ProgramRun::Outcome::Finished);
        QCOMPARE(failed.exitCode, 1);
        QCOMPARE(failed.output.trimmed(), QByteArray("Error: source file could not be loaded"));

        QCOMPARE(runFake("crash", {.timeoutMs = 10000}).outcome, ProgramRun::Outcome::Crashed);
        QCOMPARE(runProgram("/nonexistent/soffice", {}, {.timeoutMs = 10000}).outcome, ProgramRun::Outcome::FailedToStart);
        QCOMPARE(runFake("hang", {.timeoutMs = 300}).outcome, ProgramRun::Outcome::TimedOut);
    }

    // On Linux soffice is a script that starts soffice.bin, which would otherwise keep running
    // and hold its profile after a cancel (#343).
    void cancellingAlsoStopsWhatTheProgramStarted()
    {
#ifdef Q_OS_WIN
        QSKIP("on Windows only the direct child is stopped (process.h)");
#else
        QTemporaryDir dir;
        const QString pidFile = dir.filePath("grandchild.pid");
        ProgramOptions options;
        options.environment.insert(fakesoffice::kPidFile, pidFile);
        std::atomic_bool cancel = false;
        options.cancel = &cancel;
        options.timeoutMs = 60000;
        std::thread canceller([&] {
            for (QDeadlineTimer deadline(30000); !deadline.hasExpired() && !QFile::exists(pidFile);)
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            cancel = true;
        });
        const ProgramRun run = runFake("spawn", options);
        canceller.join();
        verifyGrandchildStopped(pidFile);
        QCOMPARE(run.outcome, ProgramRun::Outcome::Cancelled);
#endif
    }

    // A soffice script that dies by a signal mustn't leave soffice.bin converting.
    void aCrashAlsoStopsWhatTheProgramStarted()
    {
#ifdef Q_OS_WIN
        QSKIP("on Windows only the direct child is stopped (process.h)");
#else
        QTemporaryDir dir;
        const QString pidFile = dir.filePath("grandchild.pid");
        ProgramOptions options;
        options.environment.insert(fakesoffice::kPidFile, pidFile);
        options.timeoutMs = 60000;
        const ProgramRun run = runFake("spawn-crash", options);
        verifyGrandchildStopped(pidFile);
        QCOMPARE(run.outcome, ProgramRun::Outcome::Crashed);
#endif
    }

private:
#ifndef Q_OS_WIN
    // The grandchild whose process id the fake wrote to `pidFile` stops. It's killed anyway when
    // the check fails, so a failing run leaves no fake soffice behind.
    static void verifyGrandchildStopped(const QString &pidFile)
    {
        QFile file(pidFile);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const pid_t grandchild = file.readAll().trimmed().toInt();
        QVERIFY(grandchild > 0);
        const auto alive = [grandchild] { return ::kill(grandchild, 0) == 0; };
        auto killLeftover = qScopeGuard([&] {
            if (alive())
                ::kill(grandchild, SIGKILL);
        });
        QTRY_VERIFY_WITH_TIMEOUT(!alive(), 10000);
        killLeftover.dismiss();
    }
#endif
};

FAKESOFFICE_TEST_MAIN(ProcessTest, QTEST_QAPP_SETUP(QCoreApplication))
#include "tst_process.moc"
