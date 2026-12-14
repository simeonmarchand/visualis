#pragma once

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

namespace visualis {

// Looking for a library file that went missing in the folders the operator chose (#421).
// Safe to call from any thread.

// A file name as the search compares it: ignoring case and how accents are written.
QString fileNameKey(const QString &name);

// The files in `folders` and their subfolders named one of `names` (fileNameKey). Keyed by
// fileNameKey, each list sorted by path, with no path twice. Links and hidden folders aren't
// searched; `stop` is checked between entries. With no names, no folder is read.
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

// What became of one missing file, for the report.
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

SearchReport reportFor(const QList<SearchOutcome> &outcomes);

} // namespace visualis
