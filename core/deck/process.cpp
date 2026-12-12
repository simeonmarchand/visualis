#include "deck/process.h"

#include <QDeadlineTimer>
#include <QProcess>

#ifdef Q_OS_UNIX
#include <csignal>
#include <unistd.h>
#endif

namespace visualis {

namespace {

// Kills what the program started, such as soffice.bin under the Linux soffice script. A group
// id can't be reused while any member of the group is alive, so this reaches only them.
void killGroup(qint64 pid)
{
#ifdef Q_OS_UNIX
    if (pid > 0)
        ::kill(-pid_t(pid), SIGKILL);
#else
    Q_UNUSED(pid)
#endif
}

void killAll(QProcess &process)
{
    killGroup(process.processId());
    process.kill();
    process.waitForFinished(1000);
}

} // namespace

ProgramRun runProgram(const QString &program, const QStringList &args, const ProgramOptions &options)
{
    using Outcome = ProgramRun::Outcome;
    ProgramRun run;
    QProcess process;
    process.setProcessEnvironment(options.environment);
    process.setStandardInputFile(QProcess::nullDevice());
    if (options.withErrors)
        process.setProcessChannelMode(QProcess::MergedChannels);
    else
        process.setStandardErrorFile(QProcess::nullDevice());
#ifdef Q_OS_UNIX
    process.setChildProcessModifier([] { ::setpgid(0, 0); });
#endif
    const QDeadlineTimer deadline(options.timeoutMs);
    process.start(program, args);
    if (!process.waitForStarted(int(deadline.remainingTime()))) {
        const bool timedOut = process.error() == QProcess::Timedout;
        if (timedOut)
            killAll(process);
        run.outcome = timedOut ? Outcome::TimedOut : Outcome::FailedToStart;
        return run;
    }
    const qint64 pid = process.processId();
    // Wait in short steps, so a cancel takes effect within one step.
    constexpr int kStepMs = 50;
    while (!process.waitForFinished(kStepMs)) {
        std::optional<Outcome> stop;
        if (process.bytesAvailable() > kMaxProgramOutput)
            stop = Outcome::OutputTooLong;
        else if (options.cancel && options.cancel->load())
            stop = Outcome::Cancelled;
        else if (deadline.hasExpired())
            stop = Outcome::TimedOut;
        if (stop) {
            killAll(process);
            run.outcome = *stop;
            return run;
        }
    }
    const bool crashed = process.exitStatus() != QProcess::NormalExit;
    // A program that crashed or failed may have left what it started still running.
    if (crashed || process.exitCode() != 0)
        killGroup(pid);
    if (process.bytesAvailable() > kMaxProgramOutput) {
        run.outcome = Outcome::OutputTooLong;
        return run;
    }
    run.outcome = crashed ? Outcome::Crashed : Outcome::Finished;
    run.exitCode = process.exitCode();
    run.output = process.readAllStandardOutput();
    return run;
}

std::optional<QByteArray> runForOutput(const QString &program, const QStringList &args, int timeoutMs,
                                       const std::atomic_bool *cancel)
{
    ProgramRun run = runProgram(program, args, {.timeoutMs = timeoutMs, .cancel = cancel});
    if (run.outcome != ProgramRun::Outcome::Finished)
        return std::nullopt;
    return std::move(run.output);
}

} // namespace visualis
