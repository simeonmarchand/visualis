#include "media/mediasearch.h"
#include "media/mediafiles.h"

#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSet>

namespace visualis {

namespace {

QString nameKey(const QString &name)
{
    return name.normalized(QString::NormalizationForm_C).toCaseFolded();
}

} // namespace

QHash<QString, QStringList> filesNamed(const QStringList &folders, const QStringList &names, const std::atomic_bool *stop)
{
    QHash<QString, QString> wanted;   // key -> the name as given
    for (const QString &name : names)
        wanted.insert(nameKey(name), name);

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
            const auto name = wanted.constFind(nameKey(entry.fileName()));
            if (name == wanted.cend())
                continue;
            if (const QString canonical = entry.canonicalFilePath(); !seen.contains(canonical)) {
                seen.insert(canonical);
                found[*name] << entry.filePath();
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

} // namespace visualis
