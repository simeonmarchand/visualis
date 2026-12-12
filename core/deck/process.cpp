#include "deck/process.h"

#include <QDeadlineTimer>
#include <QProcess>

namespace visualis {

std::optional<QByteArray> runForOutput(const QString &program, const QStringList &args, int timeoutMs,
                                       const std::atomic_bool *cancel)
{
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    const QDeadlineTimer deadline(timeoutMs);
    process.start(program, args);
    if (!process.waitForStarted(int(deadline.remainingTime())))
        return std::nullopt;
    // Wait in short steps, so a cancel takes effect within one step.
    constexpr int kStepMs = 50;
    while (!process.waitForFinished(kStepMs)) {
        if (deadline.hasExpired() || (cancel && cancel->load()) || process.bytesAvailable() > kMaxProgramOutput) {
            process.kill();
            process.waitForFinished(1000);
            return std::nullopt;
        }
    }
    if (process.exitStatus() != QProcess::NormalExit || process.bytesAvailable() > kMaxProgramOutput)
        return std::nullopt;
    return process.readAllStandardOutput();
}

} // namespace visualis
