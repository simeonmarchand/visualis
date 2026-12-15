#include "media/mediasearch.h"
#include "media/mediafiles.h"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <utility>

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
    // Walks one folder at a time instead of using QDirIterator::Subdirectories, which enters
    // hidden folders regardless of the filter. Leaving out QDir::Hidden omits hidden entries,
    // and QDir::NoSymLinks omits links.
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

QStringList unreachableFolders(const QStringList &folders)
{
    QStringList out;
    for (const QString &folder : folders) {
        if (const QFileInfo info(folder); !info.isDir() || !info.isReadable())
            out << folder;
    }
    return out;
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
            if (out.error.isEmpty()) {
                out.source = candidate;
                out.error = copy.error;
            } else {
                out.skipped << QStringLiteral("%1: %2").arg(candidate, copy.error);
            }
            continue;
        }
        if (copy.hash != hash) {
            QFile::remove(copy.path);
            out.skipped << QStringLiteral("%1: not the file that was imported").arg(candidate);
            continue;
        }
        if (!out.error.isEmpty())   // passed over after all
            out.skipped << QStringLiteral("%1: %2").arg(out.source, std::exchange(out.error, {}));
        out.partial = copy.path;
        out.source = candidate;
        return out;
    }
    return out;
}

SearchReport reportFor(const QList<SearchOutcome> &outcomes, const QStringList &unreachable)
{
    using R = SearchOutcome::Result;
    const auto missingFiles = [](qsizetype n) {
        return n == 1 ? QStringLiteral("1 missing file") : QStringLiteral("%1 missing files").arg(n);
    };
    qsizetype restored = 0;
    qsizetype notFound = 0;
    qsizetype failed = 0;
    QStringList details;
    for (const QString &folder : unreachable)
        details << QStringLiteral("%1: not reachable").arg(folder);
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
    if (!unreachable.isEmpty())
        parts << (unreachable.size() == 1 ? QStringLiteral("1 search folder wasn't reachable")
                                          : QStringLiteral("%1 search folders weren't reachable").arg(unreachable.size()));
    return {parts.isEmpty() ? QStringLiteral("No media is missing.") : parts.join(QStringLiteral("; ")) + '.',
            details.join('\n')};
}

} // namespace visualis
