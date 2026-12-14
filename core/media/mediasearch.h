#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

// Looking for a library file that went missing in the folders the operator chose (#421).
// Safe to call from any thread.

// The files in `folders` and their subfolders named one of `names`, ignoring case and how
// accents are written. Keyed by the name as given, each list sorted by path, with no path
// twice. Links and hidden folders aren't searched; `stop` is checked between entries.
QHash<QString, QStringList> filesNamed(const QStringList &folders, const QStringList &names,
                                       const std::atomic_bool *stop = nullptr);

struct FoundCopy {
    QString partial;       // the copy in media/.partial/; empty when none matched
    QString source;        // the file it was copied from
    QStringList skipped;   // "<path>: <why>", for each file passed over, for the operator
    bool cancelled = false;
    bool ok() const { return !partial.isEmpty(); }
};

// Copies into media/.partial/ the first of `candidates` whose content has SHA-256 `hash`,
// reading each file once (copyToPartial). The copies of those that don't match are removed.
FoundCopy copyFirstMatching(const QStringList &candidates, const QString &hash, const QString &mediaFolder,
                            qint64 maxBytes, const std::atomic_bool *stop = nullptr);

} // namespace visualis
