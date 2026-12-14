#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

// Searches the operator's chosen folders for library files that went missing (#421).
// Safe to call from any thread.

// The key the search uses to compare file names. It ignores case and whether accents are
// composed or decomposed.
QString fileNameKey(const QString &name);

// Finds the files in `folders` and their subfolders whose fileNameKey matches one of `names`.
// The result is keyed by fileNameKey, and each list is sorted by path with no duplicates.
// Skips links and hidden folders, and checks `stop` between entries. When `names` is empty,
// reads no folder.
QHash<QString, QStringList> filesNamed(const QStringList &folders, const QStringList &names,
                                       const std::atomic_bool *stop = nullptr);

// Those of `folders` that aren't a folder this Mac can read now: an unmounted share, a folder
// that was deleted or renamed.
QStringList unreachableFolders(const QStringList &folders);

struct FoundCopy {
    QString partial;       // the copy in media/.partial/; empty when none matched
    QString source;        // the file it was copied from; when failed(), the first that couldn't be
    QString error;         // when failed(): why `source` couldn't be copied
    QStringList skipped;   // "<path>: <why>", for each other file passed over, for the operator
    bool cancelled = false;
    bool ok() const { return !partial.isEmpty(); }
    // None matched, and one couldn't be read or copied: it may be the file.
    bool failed() const { return !ok() && !error.isEmpty(); }
};

// Copies into media/.partial/ the first of `candidates` whose SHA-256 is `hash`. Reads each
// file once, through copyToPartial, and removes the copies that don't match.
FoundCopy copyFirstMatching(const QStringList &candidates, const QString &hash, const QString &mediaFolder,
                            qint64 maxBytes, const std::atomic_bool *stop = nullptr);

// The outcome for one missing file, used in the report.
struct SearchOutcome {
    enum class Result { Restored, NotFound, Failed };
    QString name;
    Result result = Result::NotFound;
    QString source;        // Restored, Failed: the file it was copied from
    QString error;         // Failed: why it couldn't be put back
    QStringList skipped;   // FoundCopy::skipped
};

struct SearchReport {
    QString line;      // one line for the operator
    QString details;   // a line per file, then its skipped files, indented
};

// The report of a search that found `outcomes`, and couldn't read the folders `unreachable`.
SearchReport reportFor(const QList<SearchOutcome> &outcomes, const QStringList &unreachable = {});

} // namespace visualis
