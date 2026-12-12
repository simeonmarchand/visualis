#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <atomic>
#include <optional>

namespace visualis {

// Runs `program` and returns its standard output once it exits. Returns nothing when the program
// can't start, crashes, runs past `timeoutMs`, prints more than kMaxProgramOutput, or `cancel`
// turns true. In the last three cases it kills the program. Blocks, so call it off the GUI thread.
//
// Only the direct child is killed, not the processes it started. On macOS soffice is the real
// program, but on Linux it's a script and on Windows a launcher, so their soffice.bin outlives it.
inline constexpr qint64 kMaxProgramOutput = 1024 * 1024;

std::optional<QByteArray> runForOutput(const QString &program, const QStringList &args, int timeoutMs,
                                       const std::atomic_bool *cancel = nullptr);

} // namespace visualis
