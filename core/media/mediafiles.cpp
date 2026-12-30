#include "media/mediafiles.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <QUuid>

#include <cerrno>
#include <cstdio>

#ifdef Q_OS_WIN
#include <io.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace visualis {

namespace {
constexpr qint64 kChunkBytes = 1024 * 1024;
const QString kPartialFolder = QStringLiteral(".partial");

// Renames within one filesystem, or fails. QFile::rename falls back to copying when the two
// paths are on different volumes, which for a video would be a multi-GB copy on the GUI
// thread (#97 review); a failed rename instead fails the import.
bool renameWithoutCopying(const QString &from, const QString &to, int *error)
{
#ifdef Q_OS_WIN
    const bool ok = _wrename(reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(from).utf16()),
                             reinterpret_cast<const wchar_t *>(QDir::toNativeSeparators(to).utf16()))
                    == 0;
#else
    const bool ok = ::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) == 0;
#endif
    *error = ok ? 0 : errno;
    return ok;
}

// Reads `in` to the end in chunks, hashing each and handing it to `each`, which returns an
// error to stop (empty to go on). One loop, so copying and rehashing can't disagree on a hash.
template <typename Each>
FileHash readChunks(QFile &in, const std::atomic_bool *stop, Each each)
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray chunk(kChunkBytes, Qt::Uninitialized);
    for (;;) {
        if (stop && stop->load())
            return {{}, true, {}};
        const qint64 n = in.read(chunk.data(), kChunkBytes);
        if (n < 0)
            return {{}, false, in.errorString()};
        if (n == 0)
            break;
        const QByteArrayView view(chunk.constData(), n);
        hash.addData(view);
        if (QString error = each(view); !error.isEmpty())
            return {{}, false, std::move(error)};
    }
    return {QString::fromLatin1(hash.result().toHex()), false, {}};
}

QString extensionOf(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    static const QRegularExpression safe(QStringLiteral("^[a-z0-9]{1,10}$"));
    return safe.match(suffix).hasMatch() ? suffix : QString();
}
} // namespace

// Waits until the file's data is on the disk rather than only in the OS's cache. The import
// commits the file's row right after publishing the file, so without this sync a power loss can
// leave a row whose file came back empty (#113). On macOS, only F_FULLFSYNC also flushes the
// drive's own cache.
bool syncToDisk(QFile &file)
{
#ifdef Q_OS_WIN
    return _commit(file.handle()) == 0;
#else
#ifdef F_FULLFSYNC
    if (::fcntl(file.handle(), F_FULLFSYNC) == 0)
        return true;   // otherwise the filesystem doesn't support it: fall back to fsync
#endif
    return ::fsync(file.handle()) == 0;
#endif
}

QString kindName(MediaAsset::Kind kind)
{
    return kind == MediaAsset::Kind::Video ? QStringLiteral("video") : QStringLiteral("image");
}

QString atEndName(MediaAsset::AtEnd atEnd)
{
    switch (atEnd) {
    case MediaAsset::AtEnd::Hold:
        return QStringLiteral("hold");
    case MediaAsset::AtEnd::Next:
        return QStringLiteral("next");
    case MediaAsset::AtEnd::Loop:
        break;
    }
    return QStringLiteral("loop");
}

std::optional<MediaAsset::AtEnd> atEndFromName(const QString &name)
{
    if (name == QLatin1String("loop"))
        return MediaAsset::AtEnd::Loop;
    if (name == QLatin1String("hold"))
        return MediaAsset::AtEnd::Hold;
    if (name == QLatin1String("next"))
        return MediaAsset::AtEnd::Next;
    return std::nullopt;
}

QString scalingName(MediaAsset::Scaling scaling)
{
    switch (scaling) {
    case MediaAsset::Scaling::Fill:
        return QStringLiteral("fill");
    case MediaAsset::Scaling::Fit:
        return QStringLiteral("fit");
    case MediaAsset::Scaling::Default:
        break;
    }
    return QStringLiteral("default");
}

std::optional<MediaAsset::Scaling> scalingFromName(const QString &name)
{
    if (name == QLatin1String("default"))
        return MediaAsset::Scaling::Default;
    if (name == QLatin1String("fill"))
        return MediaAsset::Scaling::Fill;
    if (name == QLatin1String("fit"))
        return MediaAsset::Scaling::Fit;
    return std::nullopt;
}

bool fits(MediaAsset::Scaling scaling, MediaAsset::Kind kind, bool stillsFit)
{
    if (scaling == MediaAsset::Scaling::Default)
        return kind == MediaAsset::Kind::Image && stillsFit;
    return scaling == MediaAsset::Scaling::Fit;
}

QString lengthInWords(int seconds)
{
    const int minutes = seconds / 60, rest = seconds % 60;
    if (minutes == 0)
        return rest == 1 ? QStringLiteral("1 second") : QStringLiteral("%1 seconds").arg(rest);
    if (rest == 0)
        return minutes == 1 ? QStringLiteral("1 minute") : QStringLiteral("%1 minutes").arg(minutes);
    return QStringLiteral("%1 min %2 s").arg(minutes).arg(rest);
}

QString durationText(qint64 ms)
{
    const qint64 s = (ms + 500) / 1000;
    return s >= 3600 ? QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'))
                     : QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

std::optional<MediaAsset::Kind> mediaKindFor(const QString &fileName)
{
    static const QSet<QString> images{"jpg", "jpeg", "png", "heic", "heif", "tif", "tiff", "bmp", "gif", "webp"};
    static const QSet<QString> videos{"mp4", "mov", "m4v"};
    const QString ext = extensionOf(fileName);
    if (images.contains(ext))
        return MediaAsset::Kind::Image;
    if (videos.contains(ext))
        return MediaAsset::Kind::Video;
    return std::nullopt;
}

QString partialFolder(const QString &mediaFolder, bool create)
{
    if (create) {   // whether it worked shows below, also when another import made the folder first
        QDir().mkdir(mediaFolder);
        QDir().mkdir(QDir(mediaFolder).filePath(kPartialFolder));
    }
    const QString path = containedPath(mediaFolder, kPartialFolder);
    return !path.isEmpty() && QFileInfo(path).isDir() ? path : QString();
}

QString newPartialPath(const QString &mediaFolder, const QString &suffix)
{
    return QDir(mediaFolder).filePath(kPartialFolder + '/' + QUuid::createUuid().toString(QUuid::WithoutBraces) + suffix);
}

bool notDownloaded(const QString &path)
{
#ifdef SF_DATALESS
    struct stat st;
    return ::stat(QFile::encodeName(path).constData(), &st) == 0 && (st.st_flags & SF_DATALESS);
#else
    Q_UNUSED(path);
    return false;
#endif
}

QString readWouldBlock(const QString &path)
{
    if (const QFileInfo info(path); info.exists() && !info.isFile())
        return QStringLiteral("not a regular file");
    if (notDownloaded(path))
        return QStringLiteral("it's in iCloud and not downloaded to this Mac; download it in Finder first");
    return {};
}

bool readThrough(const QString &path, const std::atomic_bool &stop)
{
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered))
        return false;
    QByteArray chunk(kChunkBytes, Qt::Uninitialized);
    while (!stop) {
        const qint64 n = in.read(chunk.data(), chunk.size());
        if (n <= 0)
            return n == 0;
    }
    return false;
}

PartialCopy copyToPartial(const QString &source, const QString &mediaFolder, qint64 maxBytes, const std::atomic_bool *stop)
{
    PartialCopy out;
    auto sourceFailed = [&](const QString &error) {
        out.error = error;
        out.sourceFailed = true;
        return out;
    };
    if (const QString blocks = readWouldBlock(source); !blocks.isEmpty())
        return sourceFailed(blocks);
    QFile in(source);
    if (!in.open(QIODevice::ReadOnly))
        return sourceFailed(in.errorString());
    if (in.size() > maxBytes) {
        return sourceFailed(QStringLiteral("too large (%1 MB; the limit is %2 MB)")
                                .arg(in.size() / (1024 * 1024)).arg(maxBytes / (1024 * 1024)));
    }
    if (partialFolder(mediaFolder, true).isEmpty()) {
        out.error = QStringLiteral("the media folder's .partial folder is missing, or a link elsewhere");
        return out;
    }
    out.extension = extensionOf(source);
    out.path = newPartialPath(mediaFolder, out.extension.isEmpty() ? QString() : '.' + out.extension);
    QFile partial(out.path);
    if (!partial.open(QIODevice::NewOnly | QIODevice::WriteOnly)) {
        out.error = partial.errorString();
        return out;
    }
    auto abandon = [&](const QString &error, bool cancelled = false) {
        partial.close();
        QFile::remove(out.path);
        out.error = error;
        out.cancelled = cancelled;
        return out;
    };

    qint64 copied = 0;
    bool writeFailed = false;
    const FileHash read = readChunks(in, stop, [&](QByteArrayView chunk) {
        copied += chunk.size();
        if (copied > maxBytes)   // it grew since it was opened
            return QStringLiteral("too large (the limit is %1 MB)").arg(maxBytes / (1024 * 1024));
        if (partial.write(chunk.constData(), chunk.size()) != chunk.size()) {
            writeFailed = true;
            return partial.errorString();
        }
        return QString();
    });
    if (read.cancelled)
        return abandon({}, true);
    if (!read.ok()) {
        abandon(read.error);
        out.sourceFailed = !writeFailed;   // a read error, or the file grew past the limit
        return out;
    }
    if (!partial.flush())
        return abandon(partial.errorString());
    if (!syncToDisk(partial))
        return abandon(QStringLiteral("couldn't write the copy to disk"));
    partial.close();
    out.hash = read.hash;
    return out;
}

PartialCopy writeToPartial(QByteArrayView bytes, const QString &mediaFolder, const QString &extension)
{
    PartialCopy out;
    if (partialFolder(mediaFolder, true).isEmpty()) {
        out.error = QStringLiteral("the media folder's .partial folder is missing, or a link elsewhere");
        return out;
    }
    out.extension = extension;
    out.path = newPartialPath(mediaFolder, extension.isEmpty() ? QString() : '.' + extension);
    QFile partial(out.path);
    if (!partial.open(QIODevice::NewOnly | QIODevice::WriteOnly)) {
        out.error = partial.errorString();
        return out;
    }
    const auto abandon = [&](const QString &error) {
        partial.close();
        QFile::remove(out.path);
        out.error = error;
        return out;
    };
    if (partial.write(bytes.constData(), bytes.size()) != bytes.size() || !partial.flush())
        return abandon(partial.errorString());
    if (!syncToDisk(partial))
        return abandon(QStringLiteral("couldn't write the file to disk"));
    partial.close();
    out.hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    return out;
}

FileHash hashFile(const QString &path, const std::atomic_bool *stop)
{
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly))
        return {{}, false, in.errorString()};
    return readChunks(in, stop, [](QByteArrayView) { return QString(); });
}

QString mediaFileFor(const QString &hash, const QString &extension)
{
    return hash.left(2) + '/' + hash + (extension.isEmpty() ? QString() : '.' + extension);
}

QString thumbnailFile(const QString &hash)
{
    return QStringLiteral("thumbs/%1.jpg").arg(hash);
}

bool isValidHash(const QString &hash)
{
    static const QRegularExpression sha256(QStringLiteral("^[0-9a-f]{64}$"));
    return sha256.match(hash).hasMatch();
}

bool isValidMediaFile(const QString &file, const QString &hash)
{
    if (!isValidHash(hash))
        return false;
    static const QRegularExpression ext(QStringLiteral("^(\\.[a-z0-9]{1,10})?$"));
    const QString stem = mediaFileFor(hash, {});
    return file.startsWith(stem) && ext.match(file.mid(stem.size())).hasMatch();
}

QString thumbnailPath(const QString &mediaFolder, const QString &hash)
{
    return isValidHash(hash) ? containedPath(mediaFolder, thumbnailFile(hash)) : QString();
}

QString containedPath(const QString &mediaFolder, const QString &relative)
{
    const QString root = QFileInfo(mediaFolder).canonicalFilePath();
    if (root.isEmpty() || relative.isEmpty() || QDir::isAbsolutePath(relative) || relative.contains(QLatin1String("..")))
        return {};
    const QString path = QDir(root).filePath(relative);
    const QFileInfo file(path);
    if (file.isSymLink())
        return {};
    // The folder it's in must be the one it names, not a link elsewhere. A folder that
    // doesn't exist yet can't be a link.
    const QFileInfo dir(file.absolutePath());
    if (dir.isSymLink() || (dir.exists() && dir.canonicalFilePath() != QDir::cleanPath(file.absolutePath())))
        return {};
    return path;
}

Publish publishPartial(const QString &partialPath, const QString &mediaFolder, const QString &relative)
{
    Publish out;
    const QString target = containedPath(mediaFolder, relative);
    if (target.isEmpty()) {
        QFile::remove(partialPath);
        out.error = QStringLiteral("the media folder holds a link where a file should be");
        return out;
    }
    const qint64 size = QFileInfo(partialPath).size();
    auto sameAlreadyThere = [&] {
        const QFileInfo there(target);
        return there.exists() && there.isFile() && !there.isSymLink() && there.size() == size;
    };
    if (!sameAlreadyThere()) {
        if (!QDir().mkpath(QFileInfo(target).absolutePath())) {
            QFile::remove(partialPath);
            out.error = QStringLiteral("couldn't create the media folder");
            return out;
        }
        if (QFileInfo::exists(target))   // a damaged leftover of the wrong size: replace it
            QFile::remove(target);
        int error = 0;
        if (renameWithoutCopying(partialPath, target, &error))
            return out;
        // Another import may have published the same content first.
        if (!sameAlreadyThere()) {
            QFile::remove(partialPath);
            out.error = error == EXDEV
                            ? QStringLiteral("part of the media folder is on another disk, so the copy can't be moved in")
                            : QStringLiteral("couldn't move the copy into the media folder");
            return out;
        }
    }
    QFile::remove(partialPath);
    out.existed = true;
    return out;
}

namespace {
template<typename Remove>
void removePartialCopiesIf(const QString &mediaFolder, Remove remove)
{
    // Only the library's own folder: never one a link points at (#97 review).
    const QString folder = partialFolder(mediaFolder, false);
    if (folder.isEmpty())
        return;
    const QDir partial(folder);
    for (const QFileInfo &f : partial.entryInfoList(QDir::Files | QDir::Hidden | QDir::System)) {
        if (!f.isSymLink() && remove(f))
            QFile::remove(f.absoluteFilePath());
    }
}
} // namespace

void removeStalePartialCopies(const QString &mediaFolder, std::chrono::seconds olderThan)
{
    const QDateTime cutoff = QDateTime::currentDateTimeUtc().addSecs(olderThan.count() * -1);
    removePartialCopiesIf(mediaFolder, [&](const QFileInfo &f) { return f.lastModified(QTimeZone::UTC) < cutoff; });
}

void removeAllPartialCopies(const QString &mediaFolder)
{
    removePartialCopiesIf(mediaFolder, [](const QFileInfo &) { return true; });
}

void removeUnusedMediaFiles(const QString &mediaFolder, const QSet<QString> &inUse)
{
    const QString root = QFileInfo(mediaFolder).canonicalFilePath();
    if (root.isEmpty())
        return;
    // Only a plain file inside the media folder: containedPath refuses a link, or a file in a
    // linked folder.
    auto removeIfContained = [&](const QString &relative) {
        const QString path = containedPath(mediaFolder, relative);
        if (!path.isEmpty() && QFileInfo(path).isFile())
            QFile::remove(path);
    };
    static const QRegularExpression prefix(QStringLiteral("^[0-9a-f]{2}$"));
    const QDir media(root);
    for (const QFileInfo &sub : media.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden)) {
        if (sub.isSymLink() || !prefix.match(sub.fileName()).hasMatch())
            continue;
        for (const QFileInfo &f : QDir(sub.absoluteFilePath()).entryInfoList(QDir::Files | QDir::Hidden | QDir::System)) {
            const QString hash = f.fileName().section('.', 0, 0);
            const QString relative = sub.fileName() + '/' + f.fileName();
            if (!f.isSymLink() && isValidMediaFile(relative, hash) && !inUse.contains(hash))
                removeIfContained(relative);
        }
    }
    const QFileInfo thumbs(media.filePath(QStringLiteral("thumbs")));
    if (!thumbs.isDir() || thumbs.isSymLink())
        return;
    for (const QFileInfo &f : QDir(thumbs.absoluteFilePath()).entryInfoList(QDir::Files | QDir::Hidden | QDir::System)) {
        const QString hash = f.fileName().section('.', 0, 0);
        if (!f.isSymLink() && isValidHash(hash) && f.fileName() == hash + QLatin1String(".jpg") && !inUse.contains(hash))
            removeIfContained(thumbnailFile(hash));
    }
}

} // namespace visualis
