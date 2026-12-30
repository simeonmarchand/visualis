#include "media/mediafiles.h"
#include "media/mediaresolve.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

// Flips one byte in place, keeping the size and the modification time, as silent disk
// corruption would.
bool flipAByte(const QString &path)
{
    const QDateTime modified = QFileInfo(path).lastModified(QTimeZone::UTC);
    QFile f(path);
    if (!f.open(QIODevice::ReadWrite))
        return false;
    QByteArray bytes = f.readAll();
    bytes[bytes.size() / 2] = char(bytes[bytes.size() / 2] ^ 0x5a);
    f.seek(0);
    f.write(bytes);
    f.close();
    return f.open(QIODevice::ReadWrite) && f.setFileTime(modified, QFileDevice::FileModificationTime);
}

// A decoder that counts its calls and fails when told to.
struct FakeDecode {
    std::shared_ptr<int> calls = std::make_shared<int>(0);
    QString error;
    MediaDecode fn() const
    {
        return [calls = calls, error = error](const QString &, MediaAsset::Kind) {
            ++*calls;
            return error;
        };
    }
};

} // namespace

// The media resolver (#98): turns an asset id into a file to play and a status.
class MediaResolveTest : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        m_assets.clear();
        m_dir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_dir->isValid());
        m_media = m_dir->filePath("media");
        QVERIFY(QDir().mkpath(m_media));
    }

    void aStoredFileIsOk()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        const MediaCheck c = checkMedia(snapshot(), a.id);
        QCOMPARE(c.status, MediaStatus::Ok);
        QVERIFY(c.ok());
        QCOMPARE(c.path, QDir(QFileInfo(m_media).canonicalFilePath()).filePath(a.file));
        QCOMPARE(c.kind, MediaAsset::Kind::Image);
        QVERIFY(c.message.isEmpty());
    }

    // #495: the check returns the video's end action to the background player.
    void theCheckSaysWhatAVideoDoesAtItsEnd()
    {
        const MediaAsset looping = add("Loop.mp4", "loop frames", MediaAsset::Kind::Video);
        const MediaAsset once = add("Countdown.mp4", "countdown frames", MediaAsset::Kind::Video);
        m_assets.last().atEnd = MediaAsset::AtEnd::Hold;
        QCOMPARE(checkMedia(snapshot(), looping.id).atEnd, MediaAsset::AtEnd::Loop);
        QCOMPARE(checkMedia(snapshot(), once.id).atEnd, MediaAsset::AtEnd::Hold);
    }

    // #574: the check returns a still's length to the code that moves to the next file.
    void theCheckSaysHowLongAStillStaysUp()
    {
        const MediaAsset plain = add("Sunrise.jpg", "sunrise pixels");
        const MediaAsset timed = add("Welcome.jpg", "welcome pixels");
        m_assets.last().stillMs = 10'000;
        QCOMPARE(checkMedia(snapshot(), plain.id).stillMs, 0);
        QCOMPARE(checkMedia(snapshot(), timed.id).stillMs, 10'000);
    }

    // #420: the check returns the file's scaling to the background player.
    void theCheckSaysHowAFileScales()
    {
        const MediaAsset plain = add("Sunrise.jpg", "sunrise pixels");
        const MediaAsset portrait = add("Baptism.jpg", "baptism pixels");
        m_assets.last().scaling = MediaAsset::Scaling::Fit;
        QCOMPARE(checkMedia(snapshot(), plain.id).scaling, MediaAsset::Scaling::Default);
        QCOMPARE(checkMedia(snapshot(), portrait.id).scaling, MediaAsset::Scaling::Fit);
    }

    void anUnknownIdSaysSo()
    {
        add("Sunrise.jpg", "sunrise pixels");
        const MediaCheck c = checkMedia(snapshot(), QUuid::createUuid());
        QCOMPARE(c.status, MediaStatus::UnknownId);
        QVERIFY(c.path.isEmpty());
        QVERIFY(!c.message.isEmpty());
    }

    void aDeletedFileIsMissing()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        QVERIFY(QFile::remove(QDir(m_media).filePath(a.file)));
        const MediaCheck c = checkMedia(snapshot(), a.id);
        QCOMPARE(c.status, MediaStatus::Missing);
        QVERIFY(c.path.isEmpty());
        QVERIFY2(c.message.contains("Sunrise.jpg"), qPrintable(c.message));
    }

    void anEmptyFileOrAFolderIsMissing()
    {
        const MediaAsset a = add("Empty.png", "x");
        QVERIFY(writeFile(QDir(m_media).filePath(a.file), {}));
        QCOMPARE(checkMedia(snapshot(), a.id).status, MediaStatus::Missing);

        const MediaAsset b = add("Folder.png", "y");
        const QString path = QDir(m_media).filePath(b.file);
        QVERIFY(QFile::remove(path));
        QVERIFY(QDir().mkpath(path));
        QCOMPARE(checkMedia(snapshot(), b.id).status, MediaStatus::Missing);
    }

    void aRowPointingOutsideTheFolderIsInvalid()
    {
        QVERIFY(writeFile(m_dir->filePath("x"), "outside"));
        MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        a.file = "../x";
        m_assets[0] = a;
        const MediaCheck c = checkMedia(snapshot(), a.id);
        QCOMPARE(c.status, MediaStatus::InvalidPath);
        QVERIFY(c.path.isEmpty());
    }

    void aSymlinkedHashFolderIsInvalid()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        const QString folder = QDir(m_media).filePath(a.contentHash.left(2));
        const QString elsewhere = m_dir->filePath("elsewhere");
        QVERIFY(QDir().rename(folder, elsewhere));
        QVERIFY(QFile::link(elsewhere, folder));
        QCOMPARE(checkMedia(snapshot(), a.id).status, MediaStatus::InvalidPath);
    }

    // The quick check is for show time: one stat, never a hash or a decode.
    void theQuickCheckPassesACorruptFile()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        QVERIFY(flipAByte(QDir(m_media).filePath(a.file)));
        QCOMPARE(checkMedia(snapshot(), a.id).status, MediaStatus::Ok);
    }

    void verificationFindsAFlippedByte()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        QVERIFY(flipAByte(QDir(m_media).filePath(a.file)));
        FakeDecode decode;
        const MediaCheck c = verifyMedia(snapshot(), a.id, decode.fn());
        QCOMPARE(c.status, MediaStatus::HashMismatch);
        QVERIFY(!c.path.isEmpty());   // it's there, just not what was imported
        QVERIFY(!c.verified);
    }

    void verificationDecodes()
    {
        const MediaAsset a = add("Motion.mp4", "motion frames", MediaAsset::Kind::Video);
        FakeDecode decode;
        const MediaCheck good = verifyMedia(snapshot(), a.id, decode.fn());
        QCOMPARE(good.status, MediaStatus::Ok);
        QCOMPARE(*decode.calls, 1);
        QVERIFY(good.verified);
        QCOMPARE(good.verified->size, qint64(QByteArray("motion frames").size()));

        decode.error = "not a video Visualis can play";
        const MediaCheck bad = verifyMedia(snapshot(), a.id, decode.fn());
        QCOMPARE(bad.status, MediaStatus::Undecodable);
        QVERIFY2(bad.message.contains("not a video Visualis can play"), qPrintable(bad.message));
    }

    void verificationStopsAtTheQuickCheckWithoutDecoding()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        QVERIFY(QFile::remove(QDir(m_media).filePath(a.file)));
        FakeDecode decode;
        QCOMPARE(verifyMedia(snapshot(), a.id, decode.fn()).status, MediaStatus::Missing);
        QCOMPARE(*decode.calls, 0);
    }

    // The session cache: a file unchanged since it was verified isn't hashed again, but is
    // still checked for and decoded.
    void aKnownGoodFileSkipsTheRehash()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        FakeDecode decode;
        const MediaCheck first = verifyMedia(snapshot(), a.id, decode.fn());
        QVERIFY(first.verified);
        QVERIFY(flipAByte(QDir(m_media).filePath(a.file)));   // same size, same time
        const MediaCheck again = verifyMedia(snapshot(), a.id, decode.fn(), nullptr, first.verified);
        QCOMPARE(again.status, MediaStatus::Ok);
        QCOMPARE(*decode.calls, 2);
    }

    void aChangedModificationTimeRehashes()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        FakeDecode decode;
        const MediaCheck first = verifyMedia(snapshot(), a.id, decode.fn());
        const QString path = QDir(m_media).filePath(a.file);
        QVERIFY(flipAByte(path));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadWrite));
        QVERIFY(f.setFileTime(first.verified->modified.addSecs(-60), QFileDevice::FileModificationTime));
        f.close();
        QCOMPARE(verifyMedia(snapshot(), a.id, decode.fn(), nullptr, first.verified).status, MediaStatus::HashMismatch);
    }

    void aStoppedVerificationIsNotAMismatch()
    {
        const MediaAsset a = add("Long.mov", QByteArray(8 * 1024 * 1024, 'x'), MediaAsset::Kind::Video);
        const std::atomic_bool stop{true};
        FakeDecode decode;
        QElapsedTimer t;
        t.start();
        const MediaCheck c = verifyMedia(snapshot(), a.id, decode.fn(), &stop);
        QVERIFY(t.elapsed() < 1000);
        QCOMPARE(c.status, MediaStatus::Stopped);
        QVERIFY(!c.verified);
        QCOMPARE(*decode.calls, 0);
    }

    // Reading a placeholder can hang until the network is back (#631).
    void verificationNeverReadsAFileThatIsStillInICloud()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        QVERIFY(flipAByte(QDir(m_media).filePath(a.file)));   // reading it would find a mismatch
        FakeDecode decode;
        QStringList asked;
        const NeedsDownload inCloud = [&asked](const QString &path) { asked << path; return true; };
        MediaSnapshot files = snapshot();
        const MediaCheck late = verifyMedia(files, a.id, decode.fn(), nullptr, std::nullopt, inCloud);
        QCOMPARE(late.status, MediaStatus::NotDownloaded);
        QCOMPARE(late.message, QStringLiteral("\"Sunrise.jpg\" is still in iCloud. Visualis downloads it before the date of a service that uses it, or when you pick it."));
        QCOMPARE(late.name, QStringLiteral("Sunrise.jpg"));
        QVERIFY(!late.ok());
        QVERIFY(!late.verified);
        QCOMPARE(asked, QStringList{late.path});
        QCOMPARE(*decode.calls, 0);
    }

    // macOS can remove the file from this Mac between the hash and the decode.
    void aFileRemovedDuringTheCheckIsntDamaged()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        FakeDecode decode;
        decode.error = "can't be opened";
        const NeedsDownload afterTheDecode = [&](const QString &) { return *decode.calls > 0; };
        QCOMPARE(verifyMedia(snapshot(), a.id, decode.fn(), nullptr, std::nullopt, afterTheDecode).status,
                 MediaStatus::NotDownloaded);
    }

    // A pick waits for the download, so the quick check counts a file in iCloud as present.
    void theQuickCheckCountsAFileInICloudAsThere()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        MediaSnapshot files = snapshot();
        files.inCloud.insert(a.contentHash, MediaStatus::DownloadFailed);
        QCOMPARE(checkMedia(files, a.id).status, MediaStatus::Ok);
    }

    // The media download's newest state replaces the state from a check that ended earlier.
    void aCheckTakesTheDownloadsState()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        MediaSnapshot files = snapshot();
        MediaCheck check = checkMedia(files, a.id);
        QCOMPARE(withDownloadState(check, files, a.id).status, MediaStatus::Ok);

        // The newest state also replaces the iCloud state that the check itself found.
        MediaCheck late = check;
        late.status = MediaStatus::NotDownloaded;
        files.inCloud.insert(a.contentHash, MediaStatus::DownloadFailed);
        const MediaCheck failed = withDownloadState(late, files, a.id);
        QCOMPARE(failed.status, MediaStatus::DownloadFailed);
        QCOMPARE(failed.message, QStringLiteral("\"Sunrise.jpg\" couldn't be downloaded from iCloud. "
                                                "Check the internet connection."));
        files.inCloud.insert(a.contentHash, MediaStatus::NoSpaceToDownload);
        const MediaCheck noSpace = withDownloadState(check, files, a.id);
        QCOMPARE(noSpace.status, MediaStatus::NoSpaceToDownload);
        QCOMPARE(noSpace.message, QStringLiteral("\"Sunrise.jpg\" couldn't be downloaded from iCloud. "
                                                 "There isn't enough free space on this Mac."));
        files.inCloud.insert(a.contentHash, MediaStatus::NotDownloaded);
        QCOMPARE(withDownloadState(noSpace, files, a.id).status, MediaStatus::NotDownloaded);

        // A download doesn't repair these files.
        for (const MediaStatus status : {MediaStatus::Missing, MediaStatus::HashMismatch, MediaStatus::Undecodable}) {
            check.status = status;
            QCOMPARE(withDownloadState(check, files, a.id).status, status);
        }
    }

    void aSnapshotIsKeyedById()
    {
        const MediaAsset a = add("A.jpg", "a");
        const MediaAsset b = add("B.jpg", "b");
        const MediaSnapshot s = snapshot();
        QCOMPARE(s.folder, m_media);
        QCOMPARE(s.assets.size(), 2);
        QCOMPARE(s.assets.value(b.id).originalName, QStringLiteral("B.jpg"));
        QCOMPARE(s.assets.value(a.id).file, a.file);
    }

    // Show mode's tiles draw an asset from its thumbnail (#407), never by decoding the file.
    void aThumbnailIsFoundByTheAssetsHash()
    {
        const MediaAsset a = add("Sunrise.jpg", "sunrise pixels");
        const MediaAsset noThumbnail = add("Dawn.jpg", "dawn pixels");
        const QString thumb = QDir(m_media).filePath(thumbnailFile(a.contentHash));
        QVERIFY(writeFile(thumb, "jpeg bytes"));

        QCOMPARE(thumbnailPath(snapshot(), a.id), QDir(QFileInfo(m_media).canonicalFilePath()).filePath(thumbnailFile(a.contentHash)));
        QCOMPARE(thumbnailPath(snapshot(), noThumbnail.id), QString());
        QCOMPARE(thumbnailPath(snapshot(), QUuid::createUuid()), QString());
        QCOMPARE(thumbnailPath(snapshot(), QUuid()), QString());

        // The lookup never joins a row's invalid hash to the folder path.
        m_assets.last().contentHash = "../../etc";
        QCOMPARE(thumbnailPath(snapshot(), noThumbnail.id), QString());
    }

private:
    // Stores the bytes where an import would, and returns the asset's row.
    MediaAsset add(const QString &name, const QByteArray &bytes, MediaAsset::Kind kind = MediaAsset::Kind::Image)
    {
        const QString hash = sha256(bytes);
        MediaAsset a{QUuid::createUuid(), hash, mediaFileFor(hash, QFileInfo(name).suffix().toLower()),
                     name, kind, 0, 0, 0, 0, {}, {}};
        writeFile(QDir(m_media).filePath(a.file), bytes);
        m_assets << a;
        return a;
    }

    MediaSnapshot snapshot() const { return snapshotOf(m_media, m_assets); }

    std::unique_ptr<QTemporaryDir> m_dir;
    QString m_media;
    QList<MediaAsset> m_assets;
};

QTEST_GUILESS_MAIN(MediaResolveTest)
#include "tst_mediaresolve.moc"
