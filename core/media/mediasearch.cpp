#include "media/mediasearch.h"
#include "media/mediafiles.h"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>

namespace visualis {

QString fileNameKey(const QString &name)
{
    return name.normalized(QString::NormalizationForm_C).toCaseFolded();
}

QHash<QString, QStringList> filesNamed(const QStringList &folders, const QStringList &names, const std::atomic_bool *stop)
{
    QSet<QString> wanted;
    for (const QString &name : names)
        wanted.insert(fileNameKey(name));
    if (wanted.isEmpty())
        return {};

    QHash<QString, QStringList> found;
    QSet<QString> seen;   // canonical paths: a folder given twice, or inside another
    // Walked folder by folder rather than with QDirIterator::Subdirectories, which enters hidden
    // folders whatever the filter says. Without QDir::Hidden, hidden entries aren't listed; with
    // NoSymLinks, neither are links.
    QStringList pending = folders;
    while (!pending.isEmpty()) {
        QDirIterator it(pending.takeLast(), QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
        while (it.hasNext()) {
            if (stop && *stop)
                return {};
            const QFileInfo entry = it.nextFileInfo();
            if (entry.isDir()) {
                pending << entry.filePath();
                continue;
            }
            const QString key = fileNameKey(entry.fileName());
            if (!wanted.contains(key))
                continue;
            if (const QString canonical = entry.canonicalFilePath(); !seen.contains(canonical)) {
                seen.insert(canonical);
                found[key] << entry.filePath();
            }
        }
    }
    for (QStringList &paths : found)
        paths.sort();
    return found;
}

FoundCopy copyFirstMatching(const QStringList &candidates, const QString &hash, const QString &mediaFolder,
                            qint64 maxBytes, const std::atomic_bool *stop)
{
    FoundCopy out;
    for (const QString &candidate : candidates) {
        const PartialCopy copy = copyToPartial(candidate, mediaFolder, maxBytes, stop);
        if (copy.cancelled) {
            out.cancelled = true;
            return out;
        }
        if (!copy.ok()) {
            out.skipped << QStringLiteral("%1: %2").arg(candidate, copy.error);
            continue;
        }
        if (copy.hash != hash) {
            QFile::remove(copy.path);
            out.skipped << QStringLiteral("%1: not the file that was imported").arg(candidate);
            continue;
        }
        out.partial = copy.path;
        out.source = candidate;
        return out;
    }
    return out;
}

SearchReport reportFor(const QList<SearchOutcome> &outcomes)
{
    using R = SearchOutcome::Result;
    const auto missingFiles = [](qsizetype n) {
        return n == 1 ? QStringLiteral("1 missing file") : QStringLiteral("%1 missing files").arg(n);
    };
    qsizetype restored = 0;
    qsizetype notFound = 0;
    qsizetype failed = 0;
    QStringList details;
    for (const SearchOutcome &o : outcomes) {
        switch (o.result) {
        case R::Restored:
            ++restored;
            details << QStringLiteral("%1: restored from %2").arg(o.name, o.source);
            break;
        case R::NotFound:
            ++notFound;
            details << QStringLiteral("%1: not found").arg(o.name);
            break;
        case R::Failed:
            ++failed;
            details << QStringLiteral("%1: found at %2, but it couldn't be put back: %3").arg(o.name, o.source, o.error);
            break;
        }
        for (const QString &skipped : o.skipped)
            details << QStringLiteral("    %1").arg(skipped);
    }
    QStringList parts;
    if (restored > 0)
        parts << QStringLiteral("Restored %1 from the search folders").arg(missingFiles(restored));
    if (notFound > 0)
        parts << QStringLiteral("%1 %2 in %3").arg(missingFiles(notFound), notFound == 1 ? "wasn't" : "weren't",
                                                   restored > 0 ? "them" : "the search folders");
    if (failed > 0)
        parts << QStringLiteral("%1 couldn't be put back").arg(missingFiles(failed));
    return {parts.isEmpty() ? QStringLiteral("No media is missing.") : parts.join(QStringLiteral("; ")) + '.',
            details.join('\n')};
}

} // namespace visualis
