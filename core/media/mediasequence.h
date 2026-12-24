#pragma once

#include <QList>
#include <QUuid>

#include <functional>

namespace visualis {

// Returns the file after `current` in a media playlist's `files` (#574). After the last file comes the
// first. Skips files that `usable` refuses. Returns null when `current` isn't in the list or no other
// file is usable.
QUuid nextInSequence(const QList<QUuid> &files, const QUuid &current, const std::function<bool(const QUuid &)> &usable);

} // namespace visualis
