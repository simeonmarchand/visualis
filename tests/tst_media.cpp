#include "library/library.h"
#include "media/backgroundref.h"
#include "media/mediafiles.h"
#include "media/mediajson.h"
#include "media/medialimits.h"
#include "media/mediaresolve.h"
#include "media/mediastore.h"
#include "service/servicestore.h"
#include "song/songstore.h"
#include "template/overrides.h"
#include "template/template.h"
#include "template/templatestore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include "otherprogram.h"

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

using namespace visualis;
using namespace std::chrono_literals;

namespace {

QString writeFile(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size())
        return {};
    return path;
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

// Every file under the folder, relative to it.
QStringList filesUnder(const QString &folder)
{
    QStringList out;
    QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext())
        out << QDir(folder).relativeFilePath(it.next());
    out.sort();
    return out;
}

MediaAsset asset(const QString &name, MediaAsset::Kind kind = MediaAsset::Kind::Image)
{
    const QString hash = sha256(name.toUtf8());
    return MediaAsset{{}, hash, mediaFileFor(hash, QFileInfo(name).suffix().toLower()), name, kind, 0, 0, 0, 0, {}, {}};
}

// Copies the bytes in and publishes them, as an import does; returns the stored asset.
MediaAsset storeFile(MediaStore &store, Library &library, const QString &dir, const QString &name, const QByteArray &bytes)
{
    const PartialCopy c = copyToPartial(writeFile(QDir(dir).filePath(name), bytes), library.mediaPath(),
                                        medialimits::kImageBytes);
    MediaAsset a{{}, c.hash, mediaFileFor(c.hash, c.extension), name, MediaAsset::Kind::Image, 0, 0, 0, 0, {}, {}};
    publishPartial(c.path, library.mediaPath(), a.file);
    store.save(a);
    return a;
}

} // namespace

class MediaTest : public QObject
{
    Q_OBJECT

private slots:
    void kindComesFromTheExtension()
    {
        QCOMPARE(mediaKindFor("Sunrise.MOV"), MediaAsset::Kind::Video);
        QCOMPARE(mediaKindFor("cross.jpeg"), MediaAsset::Kind::Image);
        QVERIFY(!mediaKindFor("notes.txt"));
        QVERIFY(!mediaKindFor("no extension"));
    }

    // A background is a media asset or a solid color (#399), stored as one string: the asset id
    // without braces, or "#RRGGBB". Old libraries hold only ids or "", which read as before.
    void backgroundIsAnAssetOrAColor()
    {
        const QUuid id = QUuid::createUuid();
        const BackgroundRef asset = backgroundFromString(id.toString(QUuid::WithoutBraces));
        QCOMPARE(asset.mediaAsset(), id);
        QVERIFY(asset.color().isEmpty());
        QCOMPARE(asset.toString(), id.toString(QUuid::WithoutBraces));
        QCOMPARE(backgroundFromString(id.toString()).mediaAsset(), id);   // with braces, as old overrides hold

        const BackgroundRef color = backgroundFromString("#1a2B3c");
        QVERIFY(color.mediaAsset().isNull());
        QCOMPARE(color.color(), QStringLiteral("#1A2B3C"));
        QCOMPARE(color.toString(), QStringLiteral("#1A2B3C"));
        QVERIFY(color.isColor() && !color.isNull());

        for (const QString &none : {QString(), QStringLiteral("not a background"), QStringLiteral("#12345"),
                                    QStringLiteral("red")}) {
            QVERIFY2(backgroundFromString(none).isNull(), qPrintable(none));
            QCOMPARE(backgroundFromString(none).toString(), QString());
        }
        QCOMPARE(BackgroundRef::media(id), asset);
    }

    // In a setter's input (#399), "" chooses none. Anything else that isn't a background is
    // refused, so a bad string never clears a saved background.
    void aSetterRefusesWhatIsntABackground()
    {
        QCOMPARE(parseBackground(""), std::optional(BackgroundRef()));
        QCOMPARE(parseBackground("#336699"), std::optional(BackgroundRef::solid("#336699")));
        const QUuid id = QUuid::createUuid();
        QCOMPARE(parseBackground(id.toString(QUuid::WithoutBraces)), std::optional(BackgroundRef::media(id)));
        QCOMPARE(parseBackground("#12"), std::nullopt);
        QCOMPARE(parseBackground("red"), std::nullopt);
    }

    // A video's length as the media pane and the service list show it (#409).
    void durationReadsAsMinutesAndSeconds()
    {
        QCOMPARE(durationText(0), QStringLiteral("0:00"));
        QCOMPARE(durationText(65'000), QStringLiteral("1:05"));
        QCOMPARE(durationText(59'600), QStringLiteral("1:00"));   // to the nearest second
        QCOMPARE(durationText(12 * 60'000 + 30'000), QStringLiteral("12:30"));
        QCOMPARE(durationText(3'600'000 + 2 * 60'000 + 3'000), QStringLiteral("1:02:03"));
    }

    void copyHashesIntoAPartialFileThatKeepsItsExtension()
    {
        QTemporaryDir in, media;
        const QByteArray bytes = QByteArray("synthetic clip ").repeated(100'000);   // over one chunk
        const PartialCopy c = copyToPartial(writeFile(in.filePath("Sunrise.MP4"), bytes), media.path(),
                                            medialimits::kVideoBytes);
        QVERIFY2(c.ok(), qPrintable(c.error));
        QCOMPARE(c.hash, sha256(bytes));
        QCOMPARE(c.extension, QStringLiteral("mp4"));
        QVERIFY(c.path.startsWith(media.filePath(".partial/")));
        QVERIFY(c.path.endsWith(".mp4"));
        QCOMPARE(readAll(c.path), bytes);
    }

    // For files Visualis makes itself, such as a deck's slide images (#343).
    void writeHashesBytesIntoANewPartialFile()
    {
        QTemporaryDir media;
        const QByteArray bytes("synthetic slide image");
        const PartialCopy c = writeToPartial(bytes, media.path(), "png");
        QVERIFY2(c.ok(), qPrintable(c.error));
        QCOMPARE(c.hash, sha256(bytes));
        QCOMPARE(c.extension, QStringLiteral("png"));
        QVERIFY(c.path.startsWith(media.filePath(".partial/")));
        QVERIFY(c.path.endsWith(".png"));
        QCOMPARE(readAll(c.path), bytes);
    }

    void writeFailsWhenThePartialFolderIsALinkElsewhere()
    {
        QTemporaryDir media, elsewhere;
        QVERIFY(QFile::link(elsewhere.path(), media.filePath(".partial")));
        const PartialCopy c = writeToPartial("bytes", media.path(), "png");
        QVERIFY(!c.ok());
        QVERIFY(c.path.isEmpty() || !QFile::exists(c.path));
        QVERIFY(QDir(elsewhere.path()).isEmpty());
    }

    void publishingMovesTheCopyUnderItsHash()
    {
        QTemporaryDir in, media;
        const QByteArray bytes("one image");
        const PartialCopy c = copyToPartial(writeFile(in.filePath("a.png"), bytes), media.path(), medialimits::kImageBytes);
        const QString file = mediaFileFor(c.hash, c.extension);
        QCOMPARE(file, c.hash.left(2) + '/' + c.hash + ".png");
        const Publish p = publishPartial(c.path, media.path(), file);
        QVERIFY2(p.ok(), qPrintable(p.error));
        QVERIFY(!p.existed);
        QCOMPARE(filesUnder(media.path()), QStringList{file});
        QCOMPARE(readAll(media.filePath(file)), bytes);
    }

    // #97 review (M7): two imports of the same content race to publish it; the second finds
    // the first's file, drops its own copy, and succeeds.
    void publishingContentAlreadyThereSucceedsAndDropsTheCopy()
    {
        QTemporaryDir in, media;
        const QByteArray bytes("the same clip");
        const QString source = writeFile(in.filePath("a.mp4"), bytes);
        const PartialCopy first = copyToPartial(source, media.path(), medialimits::kVideoBytes);
        const PartialCopy second = copyToPartial(source, media.path(), medialimits::kVideoBytes);
        const QString file = mediaFileFor(first.hash, first.extension);
        QVERIFY(publishPartial(first.path, media.path(), file).ok());
        const Publish p = publishPartial(second.path, media.path(), file);
        QVERIFY2(p.ok(), qPrintable(p.error));
        QVERIFY(p.existed);
        QCOMPARE(filesUnder(media.path()), QStringList{file});
    }

    void aDamagedFileUnderTheHashIsReplaced()
    {
        QTemporaryDir in, media;
        const QByteArray bytes("the real content");
        const PartialCopy c = copyToPartial(writeFile(in.filePath("a.png"), bytes), media.path(), medialimits::kImageBytes);
        const QString file = mediaFileFor(c.hash, c.extension);
        QVERIFY(QDir(media.path()).mkpath(c.hash.left(2)));
        QVERIFY(!writeFile(media.filePath(file), "trunc").isEmpty());   // a crash mid-write elsewhere
        const Publish p = publishPartial(c.path, media.path(), file);
        QVERIFY(p.ok() && !p.existed);
        QCOMPARE(readAll(media.filePath(file)), bytes);
    }

    void aStoppedCopyLeavesNoPartialFile()
    {
        QTemporaryDir in, media;
        const QString source = writeFile(in.filePath("Long.mov"), QByteArray(5 * 1024 * 1024, 'x'));
        const std::atomic_bool stop{true};
        const PartialCopy r = copyToPartial(source, media.path(), medialimits::kVideoBytes, &stop);
        QVERIFY(r.cancelled);
        QVERIFY(!r.ok());
        QCOMPARE(filesUnder(media.path()), QStringList{});
    }

    // #98: the resolver rehashes with hashFile; both must agree on a file's hash.
    void hashFileAgreesWithTheCopy()
    {
        QTemporaryDir in, media;
        const QByteArray bytes = QByteArray(3 * 1024 * 1024 + 17, 'v');   // more than one chunk
        const QString source = writeFile(in.filePath("Motion.mov"), bytes);
        const PartialCopy c = copyToPartial(source, media.path(), medialimits::kVideoBytes);
        QVERIFY(c.ok());
        const FileHash h = hashFile(source);
        QVERIFY(h.ok());
        QCOMPARE(h.hash, c.hash);
        QCOMPARE(h.hash, sha256(bytes));
    }

    void aStoppedHashIsCancelledNotAnError()
    {
        QTemporaryDir in;
        const QString source = writeFile(in.filePath("Long.mov"), QByteArray(5 * 1024 * 1024, 'x'));
        const std::atomic_bool stop{true};
        const FileHash h = hashFile(source, &stop);
        QVERIFY(h.cancelled);
        QVERIFY(h.error.isEmpty());
        QVERIFY(h.hash.isEmpty());
        QVERIFY(!h.ok());
    }

    void hashingAMissingFileIsAnError()
    {
        QTemporaryDir in;
        const FileHash h = hashFile(in.filePath("gone.png"));
        QVERIFY(!h.ok());
        QVERIFY(!h.cancelled);
        QVERIFY(!h.error.isEmpty());
    }

    void aFileOverTheCapIsRefusedBeforeCopying()
    {
        QTemporaryDir in, media;
        const QString source = writeFile(in.filePath("Big.png"), QByteArray(3 * 1024 * 1024, 'x'));
        const PartialCopy r = copyToPartial(source, media.path(), 2 * 1024 * 1024);
        QVERIFY(r.error.contains("too large"));
        QCOMPARE(filesUnder(media.path()), QStringList{});
    }

    void anUnreadableFileIsAnError()
    {
        QTemporaryDir media;
        const PartialCopy r = copyToPartial(media.filePath("missing.png"), media.path(), medialimits::kImageBytes);
        QVERIFY(!r.error.isEmpty());
    }

#ifndef Q_OS_WIN
    // #115: opening a FIFO blocks until something writes to it, so Stop would never get a look
    // in. Anything that isn't a regular file is refused before it's opened.
    void aFifoIsRefusedWithoutOpeningIt()
    {
        QTemporaryDir in, media;
        const QString fifo = in.filePath("loop.mov");
        QCOMPARE(::mkfifo(QFile::encodeName(fifo).constData(), 0600), 0);
        const PartialCopy r = copyToPartial(fifo, media.path(), medialimits::kVideoBytes);
        QVERIFY2(r.error.contains("not a regular file"), qPrintable(r.error));
        QVERIFY(filesUnder(media.path()).isEmpty());
    }

    // Shared by every reader of outside files, such as a deck's conversion (#343). A file in
    // iCloud that isn't downloaded can't be made in a test: macOS sets that flag itself.
    void readWouldBlockNamesWhatCantBeReadWithoutBlocking()
    {
        QTemporaryDir in;
        const QString fifo = in.filePath("pipe.pptx");
        QCOMPARE(::mkfifo(QFile::encodeName(fifo).constData(), 0600), 0);
        QCOMPARE(readWouldBlock(fifo), QStringLiteral("not a regular file"));
        QCOMPARE(readWouldBlock(in.path()), QStringLiteral("not a regular file"));
        QCOMPARE(readWouldBlock(writeFile(in.filePath("deck.pptx"), "deck")), QString());
        QCOMPARE(readWouldBlock(in.filePath("missing.pptx")), QString());
    }
#endif

    // #97 review (M6): a partial copy that's still being written may be another Visualis's;
    // only ones a crash left long ago are swept.
    void onlyStalePartialCopiesAreRemoved()
    {
        QTemporaryDir media;
        QVERIFY(QDir(media.path()).mkpath(".partial"));
        const QString fresh = writeFile(media.filePath(".partial/active.mov"), "being copied");
        const QString stale = writeFile(media.filePath(".partial/crashed.mov"), "left behind");
        QFile old(stale);
        QVERIFY(old.open(QIODevice::ReadWrite));
        QVERIFY(old.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-2 * 3600), QFileDevice::FileModificationTime));
        old.close();
        removeStalePartialCopies(media.path(), 1h);
        QCOMPARE(filesUnder(media.path()), QStringList{".partial/active.mov"});
        QVERIFY(QFile::exists(fresh));
    }

    // #545. Under the backup lock, the cleanup removes every partial copy, whatever its timestamp.
    // That includes a copy written this millisecond and a copy dated ahead of this Mac's clock,
    // which happens when the backup drive is on a server whose clock runs fast. A link in the
    // folder is still left alone, and so is what it points at.
    void removeAllPartialCopiesIgnoresTheirTime()
    {
        QTemporaryDir media, outside;
        QVERIFY(QDir(media.path()).mkpath(".partial"));
        const QString victim = writeFile(outside.filePath("victim.mov"), "not the library's");
        QVERIFY(QFile::link(victim, media.filePath(".partial/linked.mov")));
        const QString ahead = writeFile(media.filePath(".partial/ahead.mov"), "left behind");
        QFile file(ahead);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QVERIFY(file.setFileTime(QDateTime::currentDateTimeUtc().addSecs(60), QFileDevice::FileModificationTime));
        file.close();
        removeAllPartialCopies(media.path());
        QCOMPARE(filesUnder(media.path()), QStringList{".partial/linked.mov"});
        QVERIFY(QFile::exists(victim));
    }

    // #114: a crash between publishing a file and saving its row leaves a file no row uses.
    // Only those are swept: files and thumbnails named for a hash no row has. Never a link,
    // never what a link points at, and nothing else in the folder.
    void onlyMediaFilesNoRowUsesAreRemoved()
    {
        QTemporaryDir media, outside;
        const QString used = sha256("used"), unused = sha256("unused"), linked = sha256("linked"), far = sha256("far");
        const QDir dir(media.path());
        for (const QString &sub : {used.left(2), unused.left(2), linked.left(2), QString("thumbs"), QString(".partial")})
            QVERIFY(dir.mkpath(sub));
        QVERIFY(!writeFile(dir.filePath(mediaFileFor(used, "mp4")), "in use").isEmpty());
        QVERIFY(!writeFile(dir.filePath(thumbnailFile(used)), "its thumbnail").isEmpty());
        QVERIFY(!writeFile(dir.filePath(mediaFileFor(unused, "mov")), "orphan").isEmpty());
        QVERIFY(!writeFile(dir.filePath(mediaFileFor(unused, {})), "orphan without an extension").isEmpty());
        QVERIFY(!writeFile(dir.filePath(thumbnailFile(unused)), "orphan thumbnail").isEmpty());
        QVERIFY(!writeFile(dir.filePath(unused.left(2) + "/notes.txt"), "not Visualis's").isEmpty());
        QVERIFY(!writeFile(dir.filePath("README.txt"), "not Visualis's").isEmpty());
        QVERIFY(!writeFile(dir.filePath(".partial/copying.mov"), "in progress").isEmpty());
        // A hash-named link to a file outside, and a hash-named folder that's a link outside.
        const QString victim = writeFile(outside.filePath("victim.mp4"), "not the library's");
        QVERIFY(QFile::link(victim, dir.filePath(mediaFileFor(linked, "mp4"))));
        QVERIFY(QDir(outside.path()).mkpath("far"));
        const QString farVictim = writeFile(outside.filePath("far/" + far + ".mp4"), "not the library's");
        QVERIFY(QFile::link(outside.filePath("far"), dir.filePath(far.left(2))));   // the four prefixes differ

        removeUnusedMediaFiles(media.path(), {used});

        QVERIFY(QFile::exists(dir.filePath(mediaFileFor(used, "mp4"))));
        QVERIFY(QFile::exists(dir.filePath(thumbnailFile(used))));
        QVERIFY(!QFile::exists(dir.filePath(mediaFileFor(unused, "mov"))));
        QVERIFY(!QFile::exists(dir.filePath(mediaFileFor(unused, {}))));
        QVERIFY(!QFile::exists(dir.filePath(thumbnailFile(unused))));
        QVERIFY(QFile::exists(dir.filePath(unused.left(2) + "/notes.txt")));
        QVERIFY(QFile::exists(dir.filePath("README.txt")));
        QVERIFY(QFile::exists(dir.filePath(".partial/copying.mov")));
        QVERIFY(QFileInfo(dir.filePath(mediaFileFor(linked, "mp4"))).isSymLink());
        QVERIFY(QFile::exists(victim));
        QVERIFY(QFile::exists(farVictim));
    }

    // #97 review, second pass (H1): a .partial that's a link elsewhere is neither swept nor
    // copied into.
    void aSymlinkedPartialFolderIsNeverUsed()
    {
        QTemporaryDir in, media, outside;
        const QString victim = writeFile(outside.filePath("old.mov"), "not the library's");
        QFile old(victim);
        QVERIFY(old.open(QIODevice::ReadWrite));
        QVERIFY(old.setFileTime(QDateTime::currentDateTimeUtc().addSecs(-48 * 3600), QFileDevice::FileModificationTime));
        old.close();
        QVERIFY(QFile::link(outside.path(), media.filePath(".partial")));

        removeStalePartialCopies(media.path(), 1h);
        QVERIFY(QFile::exists(victim));
        QVERIFY(partialFolder(media.path(), true).isEmpty());
        const PartialCopy c = copyToPartial(writeFile(in.filePath("a.png"), "pixels"), media.path(), medialimits::kImageBytes);
        QVERIFY(!c.ok());
        QCOMPARE(filesUnder(outside.path()), QStringList{"old.mov"});
    }

    // #97 review (H2): only the exact path a hash gives is ever joined to the media folder.
    void onlyAHashsOwnPathIsAValidFile()
    {
        const QString hash = sha256("x");
        QVERIFY(isValidMediaFile(mediaFileFor(hash, "mp4"), hash));
        QVERIFY(isValidMediaFile(mediaFileFor(hash, {}), hash));
        QVERIFY(!isValidMediaFile("../../victim", hash));
        QVERIFY(!isValidMediaFile("/etc/hosts", hash));
        QVERIFY(!isValidMediaFile(hash.left(2) + "/../" + hash + ".mp4", hash));
        QVERIFY(!isValidMediaFile(mediaFileFor(hash, "mp4"), sha256("y")));   // another hash's
        QVERIFY(!isValidMediaFile(mediaFileFor(hash, "mp4") + "/x", hash));
        QVERIFY(!isValidMediaFile("aa/aa.mp4", "aa"));                          // not a SHA-256
    }

    // H2: a tampered row pointing outside media/ loads with no file, and deleting it deletes
    // nothing outside.
    void aRowPointingOutsideTheMediaFolderTouchesNothing()
    {
        QTemporaryDir lib, outside;
        auto library = Library::open(lib.path()).library;
        const QString victim = writeFile(outside.filePath("victim.txt"), "keep me");
        const QString hash = sha256("tampered");
        QSqlQuery q(library->database());
        q.prepare("INSERT INTO media_asset (id, content_hash, file, original_name, kind, created_at) "
                  "VALUES (?, ?, ?, 'x.png', 'image', '')");
        const QUuid id = QUuid::createUuid();
        q.addBindValue(id.toString(QUuid::WithoutBraces));
        q.addBindValue(hash);
        q.addBindValue(QDir(library->mediaPath()).relativeFilePath(victim));   // ../../…/victim.txt
        QVERIFY(q.exec());

        MediaStore store(*library);
        const std::optional<MediaAsset> a = store.load(id);
        QVERIFY(a);
        QVERIFY(a->file.isEmpty());
        QCOMPARE(checkMedia(snapshotOf(library->mediaPath(), store.list()), id).status, MediaStatus::InvalidPath);
        QVERIFY(store.remove(id).ok);
        QVERIFY(QFile::exists(victim));
        QVERIFY(!store.load(id));
    }

    // H2: a link in place of a hash folder, pointing elsewhere, isn't followed.
    void aSymlinkedFolderInsideMediaIsNotFollowed()
    {
        QTemporaryDir lib, in, outside;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        const MediaAsset a = storeFile(store, *library, in.path(), "Cross.png", "cross pixels");
        QVERIFY(checkMedia(snapshotOf(library->mediaPath(), store.list()), a.id).ok());

        // Replace the asset's folder with a link to a folder holding a file of the same name.
        const QString folder = QDir(library->mediaPath()).filePath(a.contentHash.left(2));
        QVERIFY(QDir(folder).removeRecursively());
        const QString victim = writeFile(QDir(outside.path()).filePath(QFileInfo(a.file).fileName()), "keep me");
        QVERIFY(QFile::link(outside.path(), folder));

        QCOMPARE(checkMedia(snapshotOf(library->mediaPath(), store.list()), a.id).status, MediaStatus::InvalidPath);
        QVERIFY(store.remove(a.id).ok);
        QVERIFY(QFile::exists(victim));
    }

    // The media folder itself may be a link, e.g. to an external drive.
    void aSymlinkedMediaFolderIsFine()
    {
        QTemporaryDir lib, drive, in;
        QVERIFY(QFile::link(drive.path(), lib.filePath("media")));
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        const MediaAsset a = storeFile(store, *library, in.path(), "Cross.png", "cross pixels");
        const MediaCheck c = checkMedia(snapshotOf(library->mediaPath(), store.list()), a.id);
        QVERIFY(c.ok());
        QCOMPARE(readAll(c.path), QByteArray("cross pixels"));
        QVERIFY(store.remove(a.id).ok);
        QCOMPARE(filesUnder(drive.path()), QStringList{});
    }

    void storeSavesLoadsAndRefusesADuplicateHash()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        MediaAsset a = asset("Sunrise.mp4", MediaAsset::Kind::Video);
        a.width = 1920;
        a.height = 1080;
        a.durationMs = 30'000;
        a.frameRate = 29.97;
        a.codec = "H.264";
        QVERIFY(store.save(a).ok);
        QVERIFY(!a.id.isNull());
        QVERIFY(a.created.isValid());

        const std::optional<MediaAsset> loaded = store.load(a.id);
        QVERIFY(loaded);
        QCOMPARE(loaded->file, a.file);
        QCOMPARE(loaded->originalName, QStringLiteral("Sunrise.mp4"));
        QCOMPARE(loaded->kind, MediaAsset::Kind::Video);
        QCOMPARE(loaded->width, 1920);
        QCOMPARE(loaded->durationMs, 30'000);
        QCOMPARE(loaded->frameRate, 29.97);
        QCOMPARE(loaded->codec, QStringLiteral("H.264"));
        QCOMPARE(store.findByHash(a.contentHash)->id, a.id);
        QVERIFY(!store.findByHash(sha256("other")));

        MediaAsset again = a;
        again.id = QUuid();
        again.file = mediaFileFor(a.contentHash, "mov");
        const MediaStore::Result dup = store.save(again);
        QVERIFY(!dup.ok);
        QVERIFY2(dup.error.contains("already"), qPrintable(dup.error));
        QCOMPARE(store.list().size(), 1);

        MediaAsset outside = asset("x.png");
        outside.file = "../../x.png";
        QVERIFY(!store.save(outside).ok);

        a.originalName = "Sunrise loop.mp4";
        QVERIFY(store.save(a).ok);
        QCOMPARE(store.load(a.id)->originalName, a.originalName);
    }

    // #495: the end action belongs to the asset, and a video loops unless the operator sets it to
    // play once.
    void aVideoLoopsUntilSetToHoldAtItsEnd()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        MediaAsset a = asset("Countdown.mp4", MediaAsset::Kind::Video);
        QVERIFY(store.save(a).ok);
        QCOMPARE(store.load(a.id)->atEnd, MediaAsset::AtEnd::Loop);

        QVERIFY(store.setAtEnd(a.id, MediaAsset::AtEnd::Hold).ok);
        QCOMPARE(store.load(a.id)->atEnd, MediaAsset::AtEnd::Hold);
        QCOMPARE(store.list().first().atEnd, MediaAsset::AtEnd::Hold);
        // A later save of the asset keeps its end action.
        a = *store.load(a.id);
        a.originalName = "Countdown 5 min.mp4";
        QVERIFY(store.save(a).ok);
        QCOMPARE(store.load(a.id)->atEnd, MediaAsset::AtEnd::Hold);

        QVERIFY(store.setAtEnd(a.id, MediaAsset::AtEnd::Loop).ok);
        QCOMPARE(store.load(a.id)->atEnd, MediaAsset::AtEnd::Loop);

        const MediaStore::Result gone = store.setAtEnd(QUuid::createUuid(), MediaAsset::AtEnd::Hold);
        QVERIFY(!gone.ok);
        QVERIFY2(gone.error.contains("no longer in the library"), qPrintable(gone.error));

        // A still image has no end action.
        MediaAsset still = asset("Cross.png");
        QVERIFY(store.save(still).ok);
        const MediaStore::Result refused = store.setAtEnd(still.id, MediaAsset::AtEnd::Hold);
        QVERIFY(!refused.ok);
        QVERIFY2(refused.error.contains("Only a video"), qPrintable(refused.error));
        QCOMPARE(store.load(still.id)->atEnd, MediaAsset::AtEnd::Loop);
    }

    // The column stores names, so a new end action such as "next" from #420 needs no new column.
    void endActionsAreStoredByName()
    {
        QCOMPARE(atEndName(MediaAsset::AtEnd::Loop), QStringLiteral("loop"));
        QCOMPARE(atEndName(MediaAsset::AtEnd::Hold), QStringLiteral("hold"));
        QCOMPARE(atEndFromName("loop"), std::optional(MediaAsset::AtEnd::Loop));
        QCOMPARE(atEndFromName("hold"), std::optional(MediaAsset::AtEnd::Hold));
        QVERIFY(!atEndFromName("next"));
        QVERIFY(!atEndFromName(""));

        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        MediaAsset a = asset("Countdown.mp4", MediaAsset::Kind::Video);
        QVERIFY(store.save(a).ok);
        QVERIFY(store.setAtEnd(a.id, MediaAsset::AtEnd::Hold).ok);
        QSqlQuery q(library->database());
        QVERIFY(q.exec(QStringLiteral("SELECT end_action FROM media_asset")) && q.next());
        QCOMPARE(q.value(0).toString(), QStringLiteral("hold"));

        // A value that only a newer build knows loads as "loop" instead of failing.
        QVERIFY(q.exec(QStringLiteral("UPDATE media_asset SET end_action = 'next'")));
        QCOMPARE(store.load(a.id)->atEnd, MediaAsset::AtEnd::Loop);
    }

    // #420: every choice with every kind. Default is what a file did before it had a choice: an
    // image follows the Still scaling setting, and a video fills.
    void aFilesScalingDecidesWhetherItFits_data()
    {
        QTest::addColumn<MediaAsset::Scaling>("scaling");
        QTest::addColumn<MediaAsset::Kind>("kind");
        QTest::addColumn<bool>("stillsFit");
        QTest::addColumn<bool>("expected");
        using Kind = MediaAsset::Kind;
        using Scaling = MediaAsset::Scaling;
        QTest::newRow("default image, stills fill") << Scaling::Default << Kind::Image << false << false;
        QTest::newRow("default image, stills fit") << Scaling::Default << Kind::Image << true << true;
        QTest::newRow("default video, stills fill") << Scaling::Default << Kind::Video << false << false;
        QTest::newRow("default video, stills fit") << Scaling::Default << Kind::Video << true << false;
        QTest::newRow("fill image, stills fill") << Scaling::Fill << Kind::Image << false << false;
        QTest::newRow("fill image, stills fit") << Scaling::Fill << Kind::Image << true << false;
        QTest::newRow("fill video, stills fill") << Scaling::Fill << Kind::Video << false << false;
        QTest::newRow("fill video, stills fit") << Scaling::Fill << Kind::Video << true << false;
        QTest::newRow("fit image, stills fill") << Scaling::Fit << Kind::Image << false << true;
        QTest::newRow("fit image, stills fit") << Scaling::Fit << Kind::Image << true << true;
        QTest::newRow("fit video, stills fill") << Scaling::Fit << Kind::Video << false << true;
        QTest::newRow("fit video, stills fit") << Scaling::Fit << Kind::Video << true << true;
    }
    void aFilesScalingDecidesWhetherItFits()
    {
        QFETCH(MediaAsset::Scaling, scaling);
        QFETCH(MediaAsset::Kind, kind);
        QFETCH(bool, stillsFit);
        QTEST(fits(scaling, kind, stillsFit), "expected");
    }

    // #420: images and videos both have a scaling, stored by name in its own column.
    void aFileKeepsItsScaling()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        MediaAsset still = asset("Baptism.jpg");
        MediaAsset video = asset("Countdown.mp4", MediaAsset::Kind::Video);
        video.atEnd = MediaAsset::AtEnd::Hold;
        QVERIFY(store.save(still).ok);
        QVERIFY(store.save(video).ok);
        QCOMPARE(store.load(still.id)->scaling, MediaAsset::Scaling::Default);

        QVERIFY(store.setScaling(still.id, MediaAsset::Scaling::Fit).ok);
        QVERIFY(store.setScaling(video.id, MediaAsset::Scaling::Fill).ok);
        QCOMPARE(store.load(still.id)->scaling, MediaAsset::Scaling::Fit);
        // The other columns, and the other file, stay as they were.
        const std::optional<MediaAsset> loaded = store.load(video.id);
        QCOMPARE(loaded->scaling, MediaAsset::Scaling::Fill);
        QCOMPARE(loaded->atEnd, MediaAsset::AtEnd::Hold);
        QCOMPARE(loaded->originalName, video.originalName);
        QCOMPARE(loaded->contentHash, video.contentHash);

        // A later save of the asset keeps its scaling.
        still = *store.load(still.id);
        still.originalName = "Baptism 2026.jpg";
        QVERIFY(store.save(still).ok);
        QCOMPARE(store.load(still.id)->scaling, MediaAsset::Scaling::Fit);

        const MediaStore::Result gone = store.setScaling(QUuid::createUuid(), MediaAsset::Scaling::Fit);
        QVERIFY(!gone.ok);
        QVERIFY2(gone.error.contains("no longer in the library"), qPrintable(gone.error));

        QSqlQuery q(library->database());
        q.prepare("SELECT scaling FROM media_asset WHERE id = ?");
        q.addBindValue(still.id.toString(QUuid::WithoutBraces));
        QVERIFY(q.exec() && q.next());
        QCOMPARE(q.value(0).toString(), QStringLiteral("fit"));
        // A choice that only a newer build knows loads as the default instead of failing.
        QVERIFY(q.exec(QStringLiteral("UPDATE media_asset SET scaling = 'stretch'")));
        QCOMPARE(store.load(still.id)->scaling, MediaAsset::Scaling::Default);
    }

    void scalingsHaveNames()
    {
        QCOMPARE(scalingName(MediaAsset::Scaling::Default), QStringLiteral("default"));
        QCOMPARE(scalingName(MediaAsset::Scaling::Fill), QStringLiteral("fill"));
        QCOMPARE(scalingName(MediaAsset::Scaling::Fit), QStringLiteral("fit"));
        QCOMPARE(scalingFromName("default"), std::optional(MediaAsset::Scaling::Default));
        QCOMPARE(scalingFromName("fill"), std::optional(MediaAsset::Scaling::Fill));
        QCOMPARE(scalingFromName("fit"), std::optional(MediaAsset::Scaling::Fit));
        QVERIFY(!scalingFromName("stretch"));
        QVERIFY(!scalingFromName(""));
    }

    // H1: another program holding the write lock makes a save fail at once with `busy`, so the
    // GUI thread retries later instead of waiting out the 5 s busy timeout.
    void aSaveWhileAnotherProgramWritesIsBusyAtOnce()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        MediaAsset kept = asset("Kept.png");
        QVERIFY(store.save(kept).ok);
        {
            OtherProgram other(library->folder());
            QVERIFY(other.holdWriteLock());

            QElapsedTimer t;
            t.start();
            MediaAsset a = asset("Cross.png");
            const MediaStore::Result saved = store.save(a);
            const MediaStore::Result scaled = store.setScaling(kept.id, MediaAsset::Scaling::Fit);
            const MediaStore::Result removed = store.remove(kept.id);
            QVERIFY(!saved.ok && saved.busy);
            QVERIFY(!scaled.ok && scaled.busy);
            QVERIFY(!removed.ok && removed.busy);
            QVERIFY_DIDNT_WAIT_ON_LOCK(t.elapsed());

            QVERIFY(other.releaseLock());
        }
        MediaAsset a = asset("Cross.png");
        QVERIFY(store.save(a).ok);   // the busy timeout is back for everything else
    }

    void listIsSortedByNameIgnoringCase()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        for (const char *name : {"waves.mp4", "Cross.png", "aurora.mov"}) {
            MediaAsset a = asset(name);
            QVERIFY(store.save(a).ok);
        }
        QStringList names;
        for (const MediaAsset &a : store.list())
            names << a.originalName;
        QCOMPARE(names, (QStringList{"aurora.mov", "Cross.png", "waves.mp4"}));
    }

    void contentHashesListsEveryRowsHash()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        QCOMPARE(store.contentHashes(), std::optional(QSet<QString>{}));
        MediaAsset a = asset("waves.mp4"), b = asset("Cross.png");
        QVERIFY(store.save(a).ok && store.save(b).ok);
        QCOMPARE(store.contentHashes(), std::optional(QSet<QString>{a.contentHash, b.contentHash}));
    }

    // Deleting asks first when a service shows the asset.
    void usedByNamesTheServicesShowingIt()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore media(*library);
        MediaAsset used = asset("Sunrise.mp4", MediaAsset::Kind::Video);
        MediaAsset unused = asset("Cross.png");
        QVERIFY(media.save(used).ok && media.save(unused).ok);

        ServiceStore services(*library);
        Service s;
        s.title = "Sunday";
        s.date = QDate(2026, 12, 6);
        ServiceItem item;
        item.kind = ServiceItem::Kind::Media;
        item.title = "Sunrise";
        item.ref = used.id;
        s.items << item;
        QVERIFY(services.save(s).ok);

        QCOMPARE(media.usedBy(used.id).services, QStringList{"Sunday"});
        QVERIFY(media.usedBy(unused.id).isEmpty());
    }

    // #99: a background set as a default or an override counts too: deleting it would leave
    // that song or service without the background it asked for.
    void usedByCountsDefaultsAndOverrides()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore media(*library);
        MediaAsset a = asset("Sunrise.mp4", MediaAsset::Kind::Video);
        QVERIFY(media.save(a).ok);

        ServiceStore services(*library);
        Service byDefault;
        byDefault.title = "Easter";
        byDefault.date = QDate(2027, 3, 28);
        byDefault.defaultBackground = BackgroundRef::media(a.id);
        Service byOverride;
        byOverride.title = "Advent";
        byOverride.date = QDate(2026, 11, 29);
        ServiceItem item;
        item.kind = ServiceItem::Kind::Text;
        item.title = "Welcome";
        overrides::setBackground(item.overrides, BackgroundRef::media(a.id));
        byOverride.items << item;
        Service unrelated;
        unrelated.title = "Midweek";
        QVERIFY(services.save(byDefault).ok && services.save(byOverride).ok && services.save(unrelated).ok);

        SongStore songs(*library);
        Song own;
        own.title = "Amazing Grace";
        own.defaultBackground = BackgroundRef::media(a.id);
        Song group;
        group.title = "Be Thou My Vision";
        group.groups = {Group{QUuid::createUuid(), "Verse 1", "", {"Be Thou my vision"}}};
        group.groups[0].defaultBackground = BackgroundRef::media(a.id);
        Song plain;
        plain.title = "Holy, Holy, Holy";
        QVERIFY(songs.save(own).ok && songs.save(group).ok && songs.save(plain).ok);

        QCOMPARE(media.usedBy(a.id), (MediaStore::UsedBy{{"Easter", "Advent"}, {"Amazing Grace", "Be Thou My Vision"}}));
    }

    // #535: a template's background counts as a use, so deleting it asks first.
    void usedByCountsATemplatesBackground()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore media(*library);
        MediaAsset a = asset("Snow.mp4", MediaAsset::Kind::Video);
        QVERIFY(media.save(a).ok);
        TemplateStore templates(*library);
        Template christmas = builtInLyricsTemplate();
        christmas.id = QUuid();
        christmas.name = "Christmas";
        christmas.background = BackgroundRef::media(a.id);
        Template colored = builtInLyricsTemplate();
        colored.id = QUuid();
        colored.name = "Navy";
        colored.background = BackgroundRef::solid("#000080");
        QVERIFY(templates.save(christmas).ok && templates.save(colored).ok);

        QCOMPARE(media.usedBy(a.id), (MediaStore::UsedBy{{}, {}, {"Christmas"}}));
    }

    // #403: a song's artwork counts as a use, so deleting the image asks for confirmation first.
    void usedByCountsASongsArtwork()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore media(*library);
        MediaAsset a = asset("Cover.jpg", MediaAsset::Kind::Image);
        QVERIFY(media.save(a).ok);
        SongStore songs(*library);
        Song s;
        s.title = "How Great Is Our God";
        s.artwork = a.id;
        QVERIFY(songs.save(s).ok);

        QCOMPARE(media.usedBy(a.id).songs, QStringList{"How Great Is Our God"});
    }

    // #360. The church logo counts as a use, so deleting its image asks first.
    void usedByCountsTheChurchLogo()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore media(*library);
        MediaAsset a = asset("Logo.png", MediaAsset::Kind::Image);
        MediaAsset b = asset("Other.png", MediaAsset::Kind::Image);
        QVERIFY(media.save(a).ok && media.save(b).ok);
        QVERIFY(library->setSetting(kChurchLogoSetting, a.id.toString(QUuid::WithoutBraces)).ok());

        QVERIFY(media.usedBy(a.id).churchLogo);
        QVERIFY(!media.usedBy(a.id).isEmpty());
        QVERIFY(!media.usedBy(b.id).churchLogo);
    }

    // PR #127 review: an override written by hand or another tool may brace or capitalize
    // the id, and liveItem still shows it, so usedBy must count it.
    void usedByCountsAnOverrideIdWrittenWithBraces()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        MediaStore media(*library);
        MediaAsset a = asset("Sunrise.mp4", MediaAsset::Kind::Video);
        QVERIFY(media.save(a).ok);
        Service s;
        s.title = "Advent";
        ServiceItem item;
        item.kind = ServiceItem::Kind::Text;
        item.title = "Welcome";
        item.overrides["background"] = a.id.toString(QUuid::WithBraces).toUpper();
        QCOMPARE(overrideBackground(item.overrides).mediaAsset(), a.id);   // what goes live
        s.items << item;
        QVERIFY(ServiceStore(*library).save(s).ok);
        QCOMPARE(media.usedBy(a.id).services, QStringList{"Advent"});
    }

    void removeDeletesTheRowFileAndThumbnail()
    {
        QTemporaryDir lib, in;
        auto library = Library::open(lib.path()).library;
        MediaStore store(*library);
        const MediaAsset a = storeFile(store, *library, in.path(), "Cross.png", "not really a png");
        QVERIFY(QDir(library->mediaPath()).mkpath("thumbs"));
        QVERIFY(!writeFile(store.thumbnailPath(a), "thumb").isEmpty());

        QVERIFY(store.remove(a.id).ok);
        QVERIFY(!store.load(a.id));
        QCOMPARE(filesUnder(library->mediaPath()), QStringList{});
        QVERIFY(!store.remove(a.id).ok);
    }

    // A library from before the media library gains an empty media_asset table and keeps its
    // songs and services.
    void anExistingLibraryGainsTheMediaTable()
    {
        QTemporaryDir dir;
        const std::vector<Migration> &all = Library::migrations();
        const auto before = std::find_if(all.begin(), all.end(), [](const Migration &m) {
            return m.statements.join(' ').contains("media_asset");
        });
        QVERIFY(before != all.end());
        QUuid serviceId;
        {
            auto old = Library::open(dir.path(), std::vector<Migration>(all.begin(), before));
            QVERIFY2(old.library, qPrintable(old.message));
            // Written as that schema had it: today's ServiceStore needs later columns.
            serviceId = QUuid::createUuid();
            QSqlQuery q(old.library->database());
            q.prepare("INSERT INTO service (id, title, created_at, updated_at) VALUES (?, 'Kept', '', '')");
            q.addBindValue(serviceId.toString(QUuid::WithoutBraces));
            QVERIFY(q.exec());
        }
        auto now = Library::open(dir.path());
        QVERIFY2(now.library, qPrintable(now.message));
        QCOMPARE(now.library->schemaVersion(), Library::latestVersion());
        QCOMPARE(ServiceStore(*now.library).load(serviceId)->title, QStringLiteral("Kept"));
        MediaStore store(*now.library);
        QVERIFY(store.list().isEmpty());
        MediaAsset a = asset("Cross.png");
        QVERIFY(store.save(a).ok);
    }

    // #495: videos imported before the end action existed keep looping.
    void videosFromBeforeTheEndActionKeepLooping()
    {
        QTemporaryDir dir;
        const std::vector<Migration> &all = Library::migrations();
        const auto before = std::find_if(all.begin(), all.end(), [](const Migration &m) {
            return m.statements.join(' ').contains("end_action");
        });
        QVERIFY(before != all.end());
        const QUuid id = QUuid::createUuid();
        {
            auto old = Library::open(dir.path(), std::vector<Migration>(all.begin(), before));
            QVERIFY2(old.library, qPrintable(old.message));
            const QString hash = sha256("old video");
            QSqlQuery q(old.library->database());
            q.prepare("INSERT INTO media_asset (id, content_hash, file, kind, created_at) VALUES (?, ?, ?, 'video', '')");
            q.addBindValue(id.toString(QUuid::WithoutBraces));
            q.addBindValue(hash);
            q.addBindValue(mediaFileFor(hash, "mp4"));
            QVERIFY(q.exec());
        }
        auto now = Library::open(dir.path());
        QVERIFY2(now.library, qPrintable(now.message));
        const std::optional<MediaAsset> loaded = MediaStore(*now.library).load(id);
        QVERIFY(loaded);
        QCOMPARE(loaded->kind, MediaAsset::Kind::Video);
        QCOMPARE(loaded->atEnd, MediaAsset::AtEnd::Loop);
    }

    // #420: files imported before they had a scaling keep today's behavior.
    void mediaFromBeforeScalingIsOnTheDefault()
    {
        QTemporaryDir dir;
        const std::vector<Migration> &all = Library::migrations();
        const auto before = std::find_if(all.begin(), all.end(), [](const Migration &m) {
            return m.statements.join(' ').contains("ADD COLUMN scaling");
        });
        QVERIFY(before != all.end());
        MediaAsset still = asset("Cross.png");
        {
            auto old = Library::open(dir.path(), std::vector<Migration>(all.begin(), before));
            QVERIFY2(old.library, qPrintable(old.message));
            QSqlQuery q(old.library->database());
            q.prepare("INSERT INTO media_asset (id, content_hash, file, kind, created_at) VALUES (?, ?, ?, 'image', '')");
            still.id = QUuid::createUuid();
            q.addBindValue(still.id.toString(QUuid::WithoutBraces));
            q.addBindValue(still.contentHash);
            q.addBindValue(still.file);
            QVERIFY(q.exec());
        }
        auto now = Library::open(dir.path());
        QVERIFY2(now.library, qPrintable(now.message));
        const std::optional<MediaAsset> loaded = MediaStore(*now.library).load(still.id);
        QVERIFY(loaded);
        QCOMPARE(loaded->scaling, MediaAsset::Scaling::Default);
    }

    // #352. An export's media.json lists every asset, and its import (#540) reads them back.
    void mediaAssetsRoundTripThroughJson()
    {
        MediaAsset video;
        video.id = QUuid::createUuid();
        video.contentHash = QString(64, u'a');
        video.file = mediaFileFor(video.contentHash, "mp4");
        video.originalName = QStringLiteral("Snow.mp4");
        video.kind = MediaAsset::Kind::Video;
        video.width = 1920;
        video.height = 1080;
        video.durationMs = 61000;
        video.frameRate = 29.97;
        video.codec = QStringLiteral("H.264");
        video.atEnd = MediaAsset::AtEnd::Hold;
        video.scaling = MediaAsset::Scaling::Fit;
        video.created = QDateTime(QDate(2026, 12, 1), QTime(9, 0, 0, 500), QTimeZone::UTC);
        MediaAsset image;
        image.id = QUuid::createUuid();
        image.contentHash = QString(64, u'b');
        image.file = mediaFileFor(image.contentHash, "jpg");
        image.originalName = QStringLiteral("Candles.jpg");
        image.created = video.created;

        const MediaJsonResult read = mediaAssetsFromJson(mediaAssetsToJson({video, image}));

        QVERIFY2(read.error.isEmpty(), qPrintable(read.error));
        QVERIFY(read.warnings.isEmpty());
        QCOMPARE(read.assets.size(), 2);
        const MediaAsset &v = read.assets[0];
        QCOMPARE(v.id, video.id);
        QCOMPARE(v.contentHash, video.contentHash);
        QCOMPARE(v.file, video.file);
        QCOMPARE(v.originalName, video.originalName);
        QCOMPARE(v.kind, MediaAsset::Kind::Video);
        QCOMPARE(v.width, 1920);
        QCOMPARE(v.height, 1080);
        QCOMPARE(v.durationMs, 61000);
        QCOMPARE(v.frameRate, 29.97);
        QCOMPARE(v.codec, video.codec);
        QCOMPARE(v.atEnd, MediaAsset::AtEnd::Hold);
        QCOMPARE(v.scaling, MediaAsset::Scaling::Fit);
        QCOMPARE(v.created, video.created);
        QCOMPARE(read.assets[1].kind, MediaAsset::Kind::Image);
        QCOMPARE(read.assets[1].scaling, MediaAsset::Scaling::Default);
    }

    // #420: an export from before scaling has no such key, and one from a later Visualis may have a
    // choice this build doesn't know. Both import on the default.
    void mediaJsonWithoutAKnownScalingReadsAsTheDefault()
    {
        MediaAsset image = asset("Candles.jpg");
        image.id = QUuid::createUuid();
        image.scaling = MediaAsset::Scaling::Fill;
        const QByteArray json = mediaAssetsToJson({image});
        QVERIFY(json.contains("\"scaling\": \"fill\""));
        for (const QByteArray &other : {QByteArray("\"later\": \"fill\""), QByteArray("\"scaling\": \"stretch\"")}) {
            const MediaJsonResult read = mediaAssetsFromJson(QByteArray(json).replace("\"scaling\": \"fill\"", other));
            QVERIFY2(read.error.isEmpty(), qPrintable(read.error));
            QCOMPARE(read.assets.size(), 1);
            QCOMPARE(read.assets.first().scaling, MediaAsset::Scaling::Default);
        }
    }

    void mediaJsonSkipsAnAssetWhoseFileIsntItsHashs()
    {
        MediaAsset bad;
        bad.id = QUuid::createUuid();
        bad.contentHash = QString(64, u'c');
        bad.file = QStringLiteral("../outside.jpg");
        bad.originalName = QStringLiteral("Outside.jpg");
        MediaAsset good = bad;
        good.id = QUuid::createUuid();
        good.file = mediaFileFor(good.contentHash, "jpg");

        const MediaJsonResult read = mediaAssetsFromJson(mediaAssetsToJson({bad, good}));

        QCOMPARE(read.assets.size(), 1);
        QCOMPARE(read.assets[0].id, good.id);
        QCOMPARE(read.warnings.size(), 1);
        QVERIFY2(read.warnings[0].contains("Outside.jpg"), qPrintable(read.warnings[0]));
    }

    void mediaJsonFromANewerVisualisIsRefused()
    {
        QCOMPARE(mediaAssetsFromJson(R"({"format": "visualis-media", "version": 2, "assets": []})").error,
                 QStringLiteral("made by a newer Visualis"));
        QVERIFY(!mediaAssetsFromJson(R"({"format": "visualis-song", "version": 1})").error.isEmpty());
    }
};

QTEST_GUILESS_MAIN(MediaTest)
#include "tst_media.moc"
