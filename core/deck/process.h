#pragma once

#include <QByteArray>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

#include <atomic>
#include <optional>

namespace visualis {

inline constexpr qint64 kMaxProgramOutput = 1024 * 1024;

struct ProgramOptions {
    int timeoutMs = 30000;
    const std::atomic_bool *cancel = nullptr;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    bool withErrors = false;   // standard error goes into `output` too
};

struct ProgramRun {
    enum class Outcome {
        Finished,        // exited on its own; see exitCode
        FailedToStart,
        Crashed,
        TimedOut,
        Cancelled,
        OutputTooLong,   // printed more than kMaxProgramOutput
    };
    Outcome outcome = Outcome::FailedToStart;
    int exitCode = 0;
    QByteArray output;   // standard output, and standard error when asked for
};

// Runs `program` until it exits. Kills it when it runs past the timeout, prints more than
// kMaxProgramOutput, or `cancel` turns true. Blocks, so call it off the GUI thread.
//
// On Unix the program runs in its own process group. When it's killed, crashes, or exits with
// an error, the rest of the group is killed too. On Linux soffice is a script, and without the
// group kill its soffice.bin would outlive it and keep its profile locked. On Windows only the
// direct child is killed, so soffice.exe's soffice.bin can outlive it. Windows isn't a target
// yet (plan 4, D1).
ProgramRun runProgram(const QString &program, const QStringList &args, const ProgramOptions &options);

// Returns runProgram's standard output. Returns nothing when the program didn't finish on its
// own because it couldn't start, crashed, or was killed.
std::optional<QByteArray> runForOutput(const QString &program, const QStringList &args, int timeoutMs,
                                       const std::atomic_bool *cancel = nullptr);

} // namespace visualis
