#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <atomic>
#include <optional>

namespace visualis {

// Runs `program` and returns its standard output once it exits. Returns nothing when the program
// can't start, crashes, runs past `timeoutMs`, or `cancel` turns true. In the last two cases it
// kills the program. Blocks, so call it off the GUI thread.
std::optional<QByteArray> runForOutput(const QString &program, const QStringList &args, int timeoutMs,
                                       const std::atomic_bool *cancel = nullptr);

} // namespace visualis
