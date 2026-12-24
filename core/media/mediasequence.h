#pragma once

#include <QList>
#include <QUuid>

#include <functional>

namespace visualis {

enum class SequenceStep { Next = 1, Previous = -1 };

// Returns the file after `current` in a media playlist's `files` (#574), or the file before it (#423).
// The list wraps at both ends. This skips files that `usable` rejects. Returns null when `current` isn't
// in the list or no other file is usable.
QUuid stepInSequence(const QList<QUuid> &files, const QUuid &current, SequenceStep step,
                     const std::function<bool(const QUuid &)> &usable);

} // namespace visualis
