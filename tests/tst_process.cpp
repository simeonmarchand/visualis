#include "childprocess.h"
#include "deck/process.h"

#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <chrono>
#include <cstdio>
#include <thread>

#ifndef Q_OS_WIN
#include <csignal>
#include <spawn.h>
#include <unistd.h>
extern char **environ;
#endif

using namespace visualis;

// Tests runForOutput (#342), which runs a converter such as soffice and kills it when it hangs or
// the caller cancels. The test binary acts as the converter.
class ProcessTest : public QObject
{
    Q_OBJECT

private slots:
    void runForOutputReturnsWhatTheProgramPrinted()
    {
        const auto output = runForOutput(QCoreApplication::applicationFilePath(), {"--fake-program", "print"}, 10000);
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
        QElapsedTimer t;
        t.start();
        QVERIFY(!runForOutput(QCoreApplication::applicationFilePath(), {"--fake-program", "hang"}, 500));
        QVERIFY2(t.elapsed() < 5000, QByteArray::number(t.elapsed()));
    }

    // A broken program that prints without end is stopped before it fills memory.
    void runForOutputGivesUpOnAProgramThatFloodsItsOutput()
    {
        QElapsedTimer t;
        t.start();
        QVERIFY(!runForOutput(QCoreApplication::applicationFilePath(), {"--fake-program", "flood"}, 60000));
        QVERIFY2(t.elapsed() < 10000, QByteArray::number(t.elapsed()));
    }

    // Quitting during a search must not wait for the timeout.
    void runForOutputStopsWhenCancelled()
    {
        std::atomic_bool cancel = false;
        std::thread canceller([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(300));
            cancel = true;
        });
        QElapsedTimer t;
        t.start();
        const auto output = runForOutput(QCoreApplication::applicationFilePath(), {"--fake-program", "hang"}, 60000, &cancel);
        canceller.join();
        QVERIFY(!output);
        QVERIFY2(t.elapsed() < 5000, QByteArray::number(t.elapsed()));
    }

    // A conversion reports why it failed, so runProgram says how the program ended.
    void runProgramReportsHowTheProgramEnded()
    {
        const QString self = QCoreApplication::applicationFilePath();
        const ProgramRun printed = runProgram(self, {"--fake-program", "print"}, {.timeoutMs = 10000});
        QCOMPARE(printed.outcome, ProgramRun::Outcome::Finished);
        QCOMPARE(printed.exitCode, 0);
        QCOMPARE(printed.output.trimmed(), QByteArray("LibreOffice 7.6.4.1 e19e193f88cd"));

        const ProgramRun failed = runProgram(self, {"--fake-program", "fail"}, {.timeoutMs = 10000, .withErrors = true});
        QCOMPARE(failed.outcome, ProgramRun::Outcome::Finished);
        QCOMPARE(failed.exitCode, 3);
        QCOMPARE(failed.output.trimmed(), QByteArray("Error: source file could not be loaded"));

        QCOMPARE(runProgram("/nonexistent/soffice", {}, {.timeoutMs = 10000}).outcome, ProgramRun::Outcome::FailedToStart);
        QCOMPARE(runProgram(self, {"--fake-program", "hang"}, {.timeoutMs = 300}).outcome, ProgramRun::Outcome::TimedOut);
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
        qputenv("VISUALIS_TEST_PIDFILE", QFile::encodeName(pidFile));
        std::atomic_bool cancel = false;
        std::thread canceller([&] {
            for (QDeadlineTimer deadline(30000); !deadline.hasExpired() && !QFile::exists(pidFile);)
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            cancel = true;
        });
        const ProgramRun run = runProgram(QCoreApplication::applicationFilePath(), {"--fake-program", "spawn"},
                                          {.timeoutMs = 60000, .cancel = &cancel});
        canceller.join();
        QCOMPARE(run.outcome, ProgramRun::Outcome::Cancelled);

        QFile file(pidFile);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const pid_t grandchild = file.readAll().trimmed().toInt();
        QVERIFY(grandchild > 0);
        const auto alive = [grandchild] { return ::kill(grandchild, 0) == 0; };
        QTRY_VERIFY_WITH_TIMEOUT(!alive(), 10000);
        if (alive())
            ::kill(grandchild, SIGKILL);
#endif
    }
};

// Child process mode. Acts as a fake soffice that prints its version, prints without end, never
// exits, or starts a copy of itself that never exits and writes that copy's process id to
// $VISUALIS_TEST_PIDFILE (as the Linux soffice script starts soffice.bin).
static int fakeProgram(char **argv)
{
#ifndef Q_OS_WIN
    if (qstrcmp(argv[2], "spawn") == 0) {
        const QByteArray self = QFile::encodeName(QCoreApplication::applicationFilePath());
        char flag[] = "--fake-program";
        char mode[] = "hang";
        char *args[] = {const_cast<char *>(self.constData()), flag, mode, nullptr};
        pid_t pid = 0;
        if (posix_spawn(&pid, self.constData(), nullptr, nullptr, args, environ) != 0)
            return 1;
        // Written whole, then renamed, so the test never reads half a number.
        const QString pidFile = qEnvironmentVariable("VISUALIS_TEST_PIDFILE");
        QFile file(pidFile + ".tmp");
        if (!file.open(QIODevice::WriteOnly) || file.write(QByteArray::number(pid)) < 0)
            return 1;
        file.close();
        if (!file.rename(pidFile))
            return 1;
    }
#endif
    if (qstrcmp(argv[2], "fail") == 0) {
        std::fputs("Error: source file could not be loaded\n", stderr);
        return 3;
    }
    if (qstrcmp(argv[2], "print") == 0) {
        std::fputs("LibreOffice 7.6.4.1 e19e193f88cd\n", stdout);
        return 0;
    }
    if (qstrcmp(argv[2], "flood") == 0) {
        const QByteArray line(1023, 'x');
        for (;;) {
            if (std::fputs((line + '\n').constData(), stdout) < 0)
                return 1;   // the parent stopped reading
        }
    }
    for (;;)
        std::this_thread::sleep_for(std::chrono::seconds(1));
}

CHILDPROCESS_TEST_MAIN(ProcessTest, QTEST_QAPP_SETUP(QCoreApplication), "--fake-program", 1, fakeProgram)
#include "tst_process.moc"
