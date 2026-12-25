#include "library/medialibrary.h"
#include "library/missingmediasearch.h"
#include "library/songlibrary.h"
#include "library/library.h"
#include "media/mediafiles.h"
#include "media/mediaprobe.h"
#include "media/mediaresolve.h"
#include "media/mediastore.h"

#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QSemaphore>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "otherprogram.h"
#include "testbuild.h"

using namespace visualis;

namespace {

const QString fixtures = QStringLiteral(FIXTURES_DIR "/media");

QString copyFixture(const QString &name, const QString &dir, const QString &as = {})
{
    const QString to = QDir(dir).filePath(as.isEmpty() ? name : as);
    return QFile::copy(fixtures + '/' + name, to) ? to : QString();
}

QString writeFile(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() ? path : QString();
}

QStringList filesUnder(const QString &folder, const QString &sub)
{
    QStringList out;
    QDirIterator it(QDir(folder).filePath(sub), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext())
        out << it.next();
    return out;
}

} // namespace

class MediaImportTest : public QObject
{
    Q_OBJECT

    std::unique_ptr<SongLibrary> m_songs;
    std::unique_ptr<MediaLibrary> m_media;
    QTemporaryDir m_lib;

    bool importAndWait(const QList<QUrl> &urls)
    {
        QSignalSpy finished(m_media.get(), &MediaLibrary::importFinished);
        if (!m_media->importFiles(urls))
            return false;
        return finished.wait(30'000);
    }
    // Imports a red image as `name` and returns its asset.
    MediaAsset importImage(const QString &dir, const QString &name)
    {
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(Qt::red);
        const QString path = QDir(dir).filePath(name);
        if (!image.save(path) || !importAndWait({QUrl::fromLocalFile(path)}))
            return {};
        return MediaStore(*m_songs->library()).findByHash(hashFile(path).hash).value_or(MediaAsset{});
    }
    bool searchAndWait(MissingMediaSearch &search)
    {
        QSignalSpy finished(&search, &MissingMediaSearch::finished);
        return search.searchLibrary() && finished.wait(timingBudget(30'000));
    }
    QVariantMap asset(const QString &name) const
    {
        for (const QVariant &v : m_media->assets()) {
            if (v.toMap().value("name") == name)
                return v.toMap();
        }
        return {};
    }

private slots:
    void initTestCase() { allowForLowPriorityThreads(); }

    // #540 thermo. Without a song library there is nothing to follow, and nothing warns.
    void withoutASongLibraryItConnectsToNothing()
    {
        QTest::failOnWarning(QRegularExpression(QStringLiteral("connect")));
        MediaLibrary media(nullptr);
        QVERIFY(media.assets().isEmpty());
    }

    void init()
    {
        QVERIFY(m_lib.isValid());
        m_songs = std::make_unique<SongLibrary>();
        QVERIFY(m_songs->openLibrary(m_lib.filePath(QString::number(QRandomGenerator::global()->generate()))));
        m_media = std::make_unique<MediaLibrary>(m_songs.get());
        QSettings().remove("media/searchFolders");
    }
    void cleanup()
    {
        m_media.reset();
        m_songs.reset();
    }

    void probeReadsAnH264Clip()
    {
        const MediaProbe p = probeMedia(fixtures + "/h264-320x180-30fps-2s.mp4", MediaAsset::Kind::Video);
#ifdef Q_OS_MACOS
        QVERIFY2(p.ok(), qPrintable(p.error));
        QCOMPARE(p.width, 320);
        QCOMPARE(p.height, 180);
        QCOMPARE(qRound(p.frameRate), 30);
        QVERIFY2(qAbs(p.durationMs - 2000) <= 50, qPrintable(QString::number(p.durationMs)));
        QCOMPARE(p.codec, QStringLiteral("H.264"));
        QVERIFY(!p.thumbnail.isNull());
        QCOMPARE(p.thumbnail.size(), QSize(320, 180));
#else
        QVERIFY(p.ok());
        QCOMPARE(p.warnings.size(), 1);
#endif
    }

    // Plan 5.6: a codec this Mac can't decode in hardware is imported with a warning. Only
    // MPEG-4 Part 2 is asserted: a CI virtual machine may decode nothing in hardware.
    void aCodecWithoutHardwareDecodeWarns()
    {
#ifndef Q_OS_MACOS
        QSKIP("video probing needs macOS");
#endif
        const MediaProbe p = probeMedia(fixtures + "/mpeg4-160x90-25fps-1s.mp4", MediaAsset::Kind::Video);
        QVERIFY2(p.ok(), qPrintable(p.error));
        QCOMPARE(p.codec, QStringLiteral("MPEG-4"));
        QCOMPARE(p.warnings.size(), 1);
        QVERIFY2(p.warnings[0].contains("hardware"), qPrintable(p.warnings[0]));
    }

    // An exported slide's background (#606) needs more pixels than the media pane's thumbnail has.
    void aVideosFirstFrameCoversTheSizeAskedFor_data()
    {
        QTest::addColumn<QSize>("bound");
        QTest::addColumn<QSize>("frame");
        QTest::newRow("larger than the video") << QSize(1920, 1080) << QSize(640, 360);
        QTest::newRow("larger than a thumbnail") << QSize(480, 270) << QSize(480, 270);
        QTest::newRow("another shape") << QSize(270, 270) << QSize(480, 270);
    }
    void aVideosFirstFrameCoversTheSizeAskedFor()
    {
        QFETCH(QSize, bound);
        QString problem;
        const QImage frame = videoFrame(fixtures + "/h264-640x360-30fps-1s.mp4", bound, problem);
#ifdef Q_OS_MACOS
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
        QTEST(frame.size(), "frame");
        QVERIFY(frame.pixelColor(frame.width() / 4, frame.height() / 4) != QColor(Qt::black));
#else
        QVERIFY(frame.isNull());
        QVERIFY(!problem.isEmpty());
#endif
    }

    // A file can hang the media framework, and quitting doesn't wait for long.
    void aStoppedVideoFrameGivesUp()
    {
        const std::atomic_bool stop = true;
        QString problem;
        QVERIFY(videoFrame(fixtures + "/h264-640x360-30fps-1s.mp4", QSize(640, 360), problem, &stop).isNull());
        QVERIFY(!problem.isEmpty());
    }

    void aVideoWithNoFrameSaysWhy()
    {
        QTemporaryDir in;
        QFile file(in.filePath("broken.mp4"));
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write("not a video") > 0);
        file.close();
        QString problem;
        QVERIFY(videoFrame(file.fileName(), QSize(1920, 1080), problem).isNull());
        QVERIFY(!problem.isEmpty());
    }

    void probeReadsAnImageAndScalesItsThumbnail()
    {
        QTemporaryDir in;
        QImage image(1600, 900, QImage::Format_RGB32);
        image.fill(Qt::darkBlue);
        QVERIFY(image.save(in.filePath("wide.png")));
        const MediaProbe p = probeMedia(in.filePath("wide.png"), MediaAsset::Kind::Image);
        QVERIFY2(p.ok(), qPrintable(p.error));
        QCOMPARE(p.width, 1600);
        QCOMPARE(p.height, 900);
        QCOMPARE(p.thumbnail.size(), QSize(320, 180));
    }

    void importStoresProbesAndThumbnails()
    {
        QTemporaryDir in;
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(in.filePath("Cross.png")));
        QVERIFY(!copyFixture("h264-320x180-30fps-2s.mp4", in.path(), "Sunrise.mp4").isEmpty());

        QVERIFY(importAndWait({QUrl::fromLocalFile(in.path())}));
        QVERIFY2(m_media->report().startsWith("Imported 2 files."), qPrintable(m_media->report()));
        const QVariantMap cross = asset("Cross.png");
        QCOMPARE(cross.value("kind").toString(), QStringLiteral("image"));
        QCOMPARE(cross.value("details").toString(), QStringLiteral("64 × 48"));
        QVERIFY(QFile::exists(cross.value("thumbnail").toUrl().toLocalFile()));
#ifdef Q_OS_MACOS
        const QVariantMap sunrise = asset("Sunrise.mp4");
        QCOMPARE(sunrise.value("kind").toString(), QStringLiteral("video"));
        QCOMPARE(sunrise.value("details").toString(), QStringLiteral("320 × 180 · 0:02 · 30 fps · H.264"));
        const QImage thumb(sunrise.value("thumbnail").toUrl().toLocalFile());
        QCOMPARE(thumb.size(), QSize(320, 180));
#endif
    }

    void anAssetsTitleIsItsNameWithoutTheExtension()
    {
        QTemporaryDir in;
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(in.filePath("Waves v2.1 final.cut.png")));
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Waves v2.1 final.cut.png"))}));
        QCOMPARE(asset("Waves v2.1 final.cut.png").value("title").toString(), QStringLiteral("Waves v2.1 final.cut"));
    }

    // #403: asset(id) finds a song's artwork even when the search filters it out.
    void assetIsFoundByIdOutsideTheSearch()
    {
        QTemporaryDir in;
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(in.filePath("Cover.png")));
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Cover.png"))}));
        const QString id = asset("Cover.png").value("id").toString();
        m_media->setSearch("no such name");
        QVERIFY(m_media->assets().isEmpty());

        const QVariantMap found = m_media->asset(id);
        QCOMPARE(found.value("name").toString(), QStringLiteral("Cover.png"));
        QVERIFY(QFile::exists(found.value("thumbnail").toUrl().toLocalFile()));
        QVERIFY(m_media->asset(QUuid::createUuid().toString(QUuid::WithoutBraces)).isEmpty());
        QVERIFY(m_media->asset("").isEmpty());
        m_media->setSearch("");
    }

    // #403 thermo: `revision` changes when the assets change, not when the search changes.
    // A binding on it, like the song's artwork, doesn't re-evaluate on every keystroke.
    void revisionFollowsTheAssetsNotTheSearch()
    {
        QTemporaryDir in;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(in.filePath("Cover.png")));
        const int before = m_media->property("revision").toInt();
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Cover.png"))}));
        const int imported = m_media->property("revision").toInt();
        QVERIFY(imported != before);
        m_media->setSearch("cover");
        QCOMPARE(m_media->property("revision").toInt(), imported);
        QVERIFY(m_media->removeAsset(asset("Cover.png").value("id").toString()));
        QVERIFY(m_media->property("revision").toInt() != imported);
        m_media->setSearch("");
    }

    // The same content under another name, or imported twice, is one asset.
    void importDeduplicatesByContent()
    {
        QTemporaryDir in;
        QVERIFY(!copyFixture("h264-320x180-30fps-2s.mp4", in.path(), "Sunrise.mp4").isEmpty());
        QVERIFY(!copyFixture("h264-320x180-30fps-2s.mp4", in.path(), "Sunrise copy.mov").isEmpty());
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.path())}));
        QCOMPARE(m_media->assets().size(), 1);
        QVERIFY2(m_media->report().contains("already in the library as \"Sunrise copy.mov\"")
                     || m_media->report().contains("already in the library as \"Sunrise.mp4\""),
                 qPrintable(m_media->report()));

        // #97 review (M5): one file too, not one per extension.
        QStringList stored = filesUnder(m_songs->library()->mediaPath(), "");
        stored.removeIf([](const QString &f) { return f.contains("/thumbs/"); });
        QCOMPARE(stored.size(), 1);

        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Sunrise.mp4"))}));
        QCOMPARE(m_media->assets().size(), 1);
        QVERIFY(m_media->report().startsWith("Imported 0 files."));
    }

    // #113: a power loss can leave a row whose file is cut short or gone. Importing the same
    // content again puts the file back, rather than saying it's already in the library.
    void reimportingRepairsAMissingOrDamagedFile_data()
    {
        QTest::addColumn<bool>("truncate");
        QTest::newRow("cut short") << true;
        QTest::newRow("gone") << false;
    }
    void reimportingRepairsAMissingOrDamagedFile()
    {
        QFETCH(bool, truncate);
        QTemporaryDir in;
        QImage image(64, 48, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(in.filePath("Cross.png")));
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Cross.png"))}));
        MediaStore store(*m_songs->library());
        QCOMPARE(store.list().size(), 1);
        const MediaAsset stored = store.list()[0];
        const QString file = checkMedia(m_media->snapshot(), stored.id).path;
        QVERIFY(!file.isEmpty());
        const qint64 size = QFileInfo(file).size();
        if (truncate)
            QVERIFY(QFile::resize(file, 0));
        else
            QVERIFY(QFile::remove(file));
        QVERIFY(QFile::remove(store.thumbnailPath(stored)));

        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Cross.png"))}));
        QVERIFY2(m_media->report().startsWith("Imported 1 file."), qPrintable(m_media->report()));
        QVERIFY2(m_media->report().contains("replaced the library's missing or damaged copy"), qPrintable(m_media->report()));
        QCOMPARE(store.list().size(), 1);
        QCOMPARE(store.list()[0].id, stored.id);   // the same asset, so services that show it still do
        QCOMPARE(QFileInfo(file).size(), size);
        QVERIFY(QFile::exists(store.thumbnailPath(stored)));
        QVERIFY(filesUnder(m_songs->library()->mediaPath(), ".partial").isEmpty());
    }

    // #421. The search restores a file missing from the library from a search folder that
    // has it. The file returns under the same asset, so services that show the asset show it
    // again.
    void aSearchFolderRestoresAMissingFile()
    {
        QTemporaryDir in;
        QTemporaryDir folder;
        const MediaAsset stored = importImage(in.path(), "Cross.png");
        QVERIFY(!stored.id.isNull());
        QVERIFY(QDir().mkpath(folder.filePath("Easter")));
        QVERIFY(QFile::copy(in.filePath("Cross.png"), folder.filePath("Easter/cross.PNG")));
        const QString file = checkMedia(m_media->snapshot(), stored.id).path;
        const qint64 size = QFileInfo(file).size();
        MediaStore store(*m_songs->library());
        QVERIFY(QFile::remove(file));
        QVERIFY(QFile::remove(store.thumbnailPath(stored)));

        MissingMediaSearch search(m_media.get());
        QVERIFY(search.addFolder(QUrl::fromLocalFile(folder.path())));
        QSignalSpy snapshot(m_media.get(), &MediaLibrary::snapshotChanged);
        QVERIFY(searchAndWait(search));

        QCOMPARE(search.report(), QStringLiteral("Restored 1 missing file from the search folders."));
        QVERIFY2(search.details().contains("Cross.png: restored from " + folder.filePath("Easter/cross.PNG")),
                 qPrintable(search.details()));
        QVERIFY(checkMedia(m_media->snapshot(), stored.id).ok());
        QCOMPARE(QFileInfo(file).size(), size);
        QVERIFY(QFile::exists(store.thumbnailPath(stored)));
        QVERIFY(!snapshot.isEmpty());   // so the preflight checks again and the tiles show it
        QCOMPARE(store.list().size(), 1);
        QVERIFY(filesUnder(m_songs->library()->mediaPath(), ".partial").isEmpty());
    }

    // A file with the same name but different content is a different picture, so the search
    // never uses it.
    void aFileWithTheNameButOtherContentIsNotUsed()
    {
        QTemporaryDir in;
        QTemporaryDir folder;
        const MediaAsset stored = importImage(in.path(), "Cross.png");
        QImage other(64, 48, QImage::Format_RGB32);
        other.fill(Qt::blue);
        QVERIFY(other.save(folder.filePath("Cross.png")));
        QVERIFY(QFile::remove(checkMedia(m_media->snapshot(), stored.id).path));

        MissingMediaSearch search(m_media.get());
        QVERIFY(search.addFolder(QUrl::fromLocalFile(folder.path())));
        QVERIFY(searchAndWait(search));

        QCOMPARE(search.report(), QStringLiteral("1 missing file wasn't in the search folders."));
        QVERIFY2(search.details().contains("Cross.png: not found") && search.details().contains("not the file that was imported"),
                 qPrintable(search.details()));
        QCOMPARE(checkMedia(m_media->snapshot(), stored.id).status, MediaStatus::Missing);
        QVERIFY(filesUnder(m_songs->library()->mediaPath(), ".partial").isEmpty());
    }

    // The folders belong to this Mac and persist across launches. Adding a folder that's
    // already listed, or a path that isn't a folder, does nothing.
    void searchFoldersAreKept()
    {
        QTemporaryDir a;
        QTemporaryDir b;
        {
            MissingMediaSearch search(m_media.get());
            QSignalSpy changed(&search, &MissingMediaSearch::foldersChanged);
            QVERIFY(search.addFolder(QUrl::fromLocalFile(a.path())));
            QVERIFY(search.addFolder(QUrl::fromLocalFile(b.path() + "/")));
            QVERIFY(!search.addFolder(QUrl::fromLocalFile(a.path())));
            QVERIFY(!search.addFolder(QUrl::fromLocalFile(a.filePath("gone"))));
            QVERIFY(!search.addFolder(QUrl("https://example.com/media")));
            QCOMPARE(changed.size(), 2);
            QVERIFY(search.removeFolder(a.path()));
            QVERIFY(!search.removeFolder(a.path()));
        }
        MissingMediaSearch later(m_media.get());
        QCOMPARE(later.folders(), QStringList{b.path()});
    }

    void nothingIsSearchedWithoutFoldersOrDuringASearch()
    {
        QTemporaryDir folder;
        MissingMediaSearch search(m_media.get());
        QVERIFY(!search.searchLibrary());
        QVERIFY(search.addFolder(QUrl::fromLocalFile(folder.path())));
        QSignalSpy finished(&search, &MissingMediaSearch::finished);
        QVERIFY(search.searchLibrary());
        QVERIFY(search.searching());
        QVERIFY(!search.searchLibrary());
        QVERIFY(finished.wait(timingBudget(30'000)));
        QVERIFY(!search.searching());
        QCOMPARE(search.report(), QStringLiteral("No media is missing."));
    }

    // After a preflight search misses a file, later preflights don't search for it again
    // until the folders change.
    void anAssetNotFoundIsLookedForAgainOnlyWhenTheFoldersChange()
    {
        QTemporaryDir in;
        QTemporaryDir folder;
        QTemporaryDir another;
        const MediaAsset stored = importImage(in.path(), "Cross.png");
        QVERIFY(QFile::copy(in.filePath("Cross.png"), another.filePath("Cross.png")));
        QVERIFY(QFile::remove(checkMedia(m_media->snapshot(), stored.id).path));
        MissingMediaSearch search(m_media.get());
        QVERIFY(search.addFolder(QUrl::fromLocalFile(folder.path())));
        QSignalSpy finished(&search, &MissingMediaSearch::finished);

        search.searchFor({stored.id});
        QVERIFY(finished.wait(timingBudget(30'000)));
        QCOMPARE(search.report(), QStringLiteral("1 missing file wasn't in the search folders."));
        search.searchFor({stored.id});
        QVERIFY(!search.searching());

        QVERIFY(search.addFolder(QUrl::fromLocalFile(another.path())));
        search.searchFor({stored.id});
        QVERIFY(finished.wait(timingBudget(30'000)));
        QCOMPARE(search.report(), QStringLiteral("Restored 1 missing file from the search folders."));
    }

    // A folder added during a search is searched once that search ends: the operator may add
    // it on seeing the preflight's warning, while the first search runs.
    void aFolderAddedDuringASearchIsSearchedNext()
    {
        QTemporaryDir in;
        QTemporaryDir folder;
        QTemporaryDir added;
        const MediaAsset stored = importImage(in.path(), "Cross.png");
        QVERIFY(QFile::copy(in.filePath("Cross.png"), added.filePath("Cross.png")));
        QVERIFY(QFile::remove(checkMedia(m_media->snapshot(), stored.id).path));
        MissingMediaSearch search(m_media.get());
        QVERIFY(search.addFolder(QUrl::fromLocalFile(folder.path())));
        QSignalSpy finished(&search, &MissingMediaSearch::finished);

        search.searchFor({stored.id});
        QVERIFY(search.searching());
        QVERIFY(search.addFolder(QUrl::fromLocalFile(added.path())));   // before it ends
        QVERIFY(finished.wait(timingBudget(30'000)));
        QCOMPARE(search.report(), QStringLiteral("Restored 1 missing file from the search folders."));
        QCOMPARE(finished.size(), 1);   // the first search's miss wasn't reported
    }

    // A file that may be the one but couldn't be copied is reported with why, and looked for
    // again when the operator searches again: the cause (permissions, a full disk) may be fixed.
    void aFileThatCouldntBeCopiedIsLookedForAgain()
    {
        QTemporaryDir in;
        QTemporaryDir folder;
        const MediaAsset stored = importImage(in.path(), "Cross.png");
        const QString candidate = folder.filePath("Cross.png");
        QVERIFY(QFile::copy(in.filePath("Cross.png"), candidate));
        QVERIFY(QFile::setPermissions(candidate, QFileDevice::Permissions{}));
        const auto readable = qScopeGuard([&] { QFile::setPermissions(candidate, QFileDevice::ReadOwner | QFileDevice::WriteOwner); });
        QVERIFY(QFile::remove(checkMedia(m_media->snapshot(), stored.id).path));
        MissingMediaSearch search(m_media.get());
        QVERIFY(search.addFolder(QUrl::fromLocalFile(folder.path())));
        QSignalSpy finished(&search, &MissingMediaSearch::finished);

        search.searchFor({stored.id});
        QVERIFY(finished.wait(timingBudget(30'000)));
        QCOMPARE(search.report(), QStringLiteral("1 missing file couldn't be put back."));
        QVERIFY2(search.details().startsWith("Cross.png: found at " + candidate + ", but it couldn't be put back: "),
                 qPrintable(search.details()));

        QVERIFY(QFile::setPermissions(candidate, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
        search.searchFor({stored.id});
        QVERIFY(!search.searching());   // not on its own
        QImage other(32, 32, QImage::Format_RGB32);
        other.fill(Qt::green);
        QVERIFY(other.save(in.filePath("Sunrise.png")));
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Sunrise.png"))}));   // nor after an import
        search.searchFor({stored.id});
        QVERIFY(!search.searching());
        QVERIFY(searchAndWait(search));   // Search now
        QCOMPARE(search.report(), QStringLiteral("Restored 1 missing file from the search folders."));

        // Gone again later: the preflight's search looks for it again.
        QVERIFY(QFile::remove(checkMedia(m_media->snapshot(), stored.id).path));
        search.searchFor({stored.id});
        QVERIFY(search.searching());
        QVERIFY(finished.wait(timingBudget(30'000)));
    }

    // An unmounted share is named, and what wasn't found while it was away is looked for again
    // when the operator checks again.
    void anUnreachableFolderIsNamedAndSearchedAgainLater()
    {
        QTemporaryDir in;
        QTemporaryDir folder;
        QTemporaryDir share;
        const MediaAsset stored = importImage(in.path(), "Cross.png");
        QVERIFY(QFile::remove(checkMedia(m_media->snapshot(), stored.id).path));
        MissingMediaSearch search(m_media.get());
        QVERIFY(search.addFolder(QUrl::fromLocalFile(folder.path())));
        QVERIFY(search.addFolder(QUrl::fromLocalFile(share.path())));
        QVERIFY(share.remove());   // unmounted
        QSignalSpy finished(&search, &MissingMediaSearch::finished);

        search.searchFor({stored.id});
        QVERIFY(finished.wait(timingBudget(30'000)));
        QCOMPARE(search.report(),
                 QStringLiteral("1 missing file wasn't in the search folders; 1 search folder wasn't reachable."));
        QVERIFY2(search.details().startsWith(share.path() + ": not reachable"), qPrintable(search.details()));

        QVERIFY(QDir().mkpath(share.path()));   // mounted again
        QVERIFY(QFile::copy(in.filePath("Cross.png"), QDir(share.path()).filePath("Cross.png")));
        search.retryFailed();   // as Check media does
        search.searchFor({stored.id});
        QVERIFY(finished.wait(timingBudget(30'000)));
        QCOMPARE(search.report(), QStringLiteral("Restored 1 missing file from the search folders."));
        QVERIFY(QDir(share.path()).removeRecursively());
    }

    void searchNowIsOfferedOnlyWithFoldersAndNoSearchRunning()
    {
        QTemporaryDir folder;
        MissingMediaSearch search(m_media.get());
        QVERIFY(!search.canSearch());
        QSignalSpy changed(&search, &MissingMediaSearch::canSearchChanged);
        QVERIFY(search.addFolder(QUrl::fromLocalFile(folder.path())));
        QVERIFY(search.canSearch());
        QVERIFY(!changed.isEmpty());
        QSignalSpy finished(&search, &MissingMediaSearch::finished);
        QVERIFY(search.searchLibrary());
        QVERIFY(!search.canSearch());
        QVERIFY(finished.wait(timingBudget(30'000)));
        QVERIFY(search.canSearch());
    }

    // When a search is requested while another runs, its assets are searched after the running
    // search ends.
    void assetsAskedForDuringASearchAreSearchedNext()
    {
        QTemporaryDir in;
        QTemporaryDir folder;
        const MediaAsset cross = importImage(in.path(), "Cross.png");
        QImage image(32, 32, QImage::Format_RGB32);
        image.fill(Qt::green);
        QVERIFY(image.save(in.filePath("Sunrise.png")));
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Sunrise.png"))}));
        const MediaAsset sunrise = *MediaStore(*m_songs->library()).findByHash(hashFile(in.filePath("Sunrise.png")).hash);
        for (const QString name : {"Cross.png", "Sunrise.png"})
            QVERIFY(QFile::copy(in.filePath(name), folder.filePath(name)));
        QVERIFY(QFile::remove(checkMedia(m_media->snapshot(), cross.id).path));
        QVERIFY(QFile::remove(checkMedia(m_media->snapshot(), sunrise.id).path));
        MissingMediaSearch search(m_media.get());
        QVERIFY(search.addFolder(QUrl::fromLocalFile(folder.path())));
        QSignalSpy finished(&search, &MissingMediaSearch::finished);

        search.searchFor({cross.id});
        search.searchFor({sunrise.id});
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 2, timingBudget(30'000));
        QVERIFY(checkMedia(m_media->snapshot(), cross.id).ok());
        QVERIFY(checkMedia(m_media->snapshot(), sunrise.id).ok());
    }

    // A search's copies for one library never go into another library.
    void openingAnotherLibraryDropsTheSearchesCopies()
    {
        QTemporaryDir in;
        QTemporaryDir folder;
        const MediaAsset stored = importImage(in.path(), "Cross.png");
        QVERIFY(QFile::copy(in.filePath("Cross.png"), folder.filePath("Cross.png")));
        QVERIFY(QFile::remove(checkMedia(m_media->snapshot(), stored.id).path));
        const QString oldMedia = m_songs->library()->mediaPath();
        MissingMediaSearch search(m_media.get());
        QVERIFY(search.addFolder(QUrl::fromLocalFile(folder.path())));
        QSignalSpy searching(&search, &MissingMediaSearch::searchingChanged);

        QVERIFY(search.searchLibrary());
        QVERIFY(m_songs->openLibrary(m_lib.filePath("other")));
        QTRY_VERIFY_WITH_TIMEOUT(!search.searching(), timingBudget(30'000));
        QVERIFY(!QFile::exists(QDir(oldMedia).filePath(stored.file)));
        QVERIFY(filesUnder(oldMedia, ".partial").isEmpty());
    }

    // #97 review (H1): while another program holds the library's write lock, the save waits
    // on a timer, not on the GUI thread; it lands once the lock is let go.
    void aLockedLibraryDelaysTheSaveWithoutBlocking()
    {
        QTemporaryDir in;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::yellow);
        QVERIFY(image.save(in.filePath("Cross.png")));
        m_media->setLockWaitLimit(60'000);   // longer than any wait below, however slow the runner
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());

        QElapsedTimer sinceTick;
        qint64 longestGap = 0;
        int ticks = 0;
        QTimer tick;
        tick.setInterval(10);
        connect(&tick, &QTimer::timeout, this, [&] {
            longestGap = qMax(longestGap, sinceTick.restart());
            ++ticks;
        });
        QSignalSpy finished(m_media.get(), &MediaLibrary::importFinished);
        QVERIFY(m_media->importFiles({QUrl::fromLocalFile(in.filePath("Cross.png"))}));
        sinceTick.start();
        tick.start();
        QTRY_VERIFY_WITH_TIMEOUT(m_media->importProgress().contains("Waiting for the library"), 5'000);
        // The window keeps running while the save waits: the timer goes on ticking, and the
        // save still hasn't happened. No fixed tick count, so a slow CI runner can't fail it.
        const int ticksBefore = ticks;
        QTRY_VERIFY_WITH_TIMEOUT(ticks - ticksBefore >= 10, 10'000);
        QVERIFY(m_media->assets().isEmpty());
        QVERIFY(other.releaseLock());
        QVERIFY(finished.wait(5'000));
        tick.stop();

        QCOMPARE(m_media->assets().size(), 1);
        QVERIFY_DIDNT_WAIT_ON_LOCK(longestGap);
    }

    // H1: a lock held past the deadline fails the file clearly, and leaves no file behind.
    void aLibraryLockedTooLongFailsTheFileAndLeavesNothing()
    {
        QTemporaryDir in;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::cyan);
        QVERIFY(image.save(in.filePath("Cross.png")));
        m_media->setLockWaitLimit(300);
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Cross.png"))}));
            QVERIFY(other.releaseLock());
        }
        QVERIFY2(m_media->report().contains("another program kept the library busy"), qPrintable(m_media->report()));
        QVERIFY(m_media->assets().isEmpty());
        QVERIFY2(filesUnder(m_songs->library()->mediaPath(), "").isEmpty(),
                 qPrintable(filesUnder(m_songs->library()->mediaPath(), "").join('\n')));
    }

    // #97 review (M4): deleting an asset while an import of the same content is under way
    // leaves the import's row with its file.
    void deletingDuringAnImportKeepsTheImportedFile()
    {
        QTemporaryDir in;
        QVERIFY(!copyFixture("h264-320x180-30fps-2s.mp4", in.path(), "Sunrise.mp4").isEmpty());
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Sunrise.mp4"))}));
        QCOMPARE(m_media->assets().size(), 1);
        const QString id = m_media->assets()[0].toMap().value("id").toString();

        QFile big(in.filePath("A long loop.mov"));
        QVERIFY(big.open(QIODevice::WriteOnly) && big.resize(qint64(300) * 1024 * 1024));
        big.close();
        QVERIFY(!copyFixture("h264-320x180-30fps-2s.mp4", in.path(), "Sunrise again.mp4").isEmpty());
        QSignalSpy finished(m_media.get(), &MediaLibrary::importFinished);
        QVERIFY(m_media->importFiles({QUrl::fromLocalFile(big.fileName()), QUrl::fromLocalFile(in.filePath("Sunrise again.mp4"))}));
        QTRY_VERIFY_WITH_TIMEOUT(!filesUnder(m_songs->library()->mediaPath(), ".partial").isEmpty(), 10'000);
        QVERIFY(m_media->removeAsset(id));   // while the worker is on the first file
        QVERIFY(finished.wait(60'000));

        MediaStore store(*m_songs->library());
        bool found = false;
        for (const MediaAsset &a : store.list()) {
            if (a.originalName == "Sunrise again.mp4") {
                found = true;
                QVERIFY2(checkMedia(m_media->snapshot(), a.id).ok(), qPrintable(a.file));
            }
        }
        QVERIFY2(found, qPrintable(m_media->report()));
    }

    // Fail soft: damaged and unknown files are skipped with a reason, and nothing of them stays
    // in media/.
    void corruptFilesAreSkippedWithAReason()
    {
        QTemporaryDir in;
        QVERIFY(!writeFile(in.filePath("broken.png"), QByteArray("\x89PNG\r\n\x1a\n not really", 19)).isEmpty());
        QVERIFY(!writeFile(in.filePath("broken.mp4"), QByteArray(4096, '\x5a')).isEmpty());
        QVERIFY(!writeFile(in.filePath("notes.txt"), "hello").isEmpty());
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::green);
        QVERIFY(image.save(in.filePath("fine.png")));

        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("broken.png")), QUrl::fromLocalFile(in.filePath("broken.mp4")),
                               QUrl::fromLocalFile(in.filePath("notes.txt")), QUrl::fromLocalFile(in.filePath("fine.png"))}));
        const QString report = m_media->report();
        QVERIFY2(report.contains("broken.png"), qPrintable(report));
        QVERIFY2(report.contains("notes.txt") && report.contains("not an image or video"), qPrintable(report));
#ifdef Q_OS_MACOS
        // Only macOS probes videos, so elsewhere broken.mp4 is imported too.
        QVERIFY2(report.startsWith("Imported 1 file."), qPrintable(report));
        QVERIFY2(report.contains("broken.mp4"), qPrintable(report));
        QCOMPARE(filesUnder(m_songs->library()->mediaPath(), "").size(), 2);   // fine.png and its thumbnail
#endif
    }

    // Stopping mid-copy removes the partial copy, and the GUI keeps running throughout.
    void aStoppedImportLeavesNoPartialFile()
    {
        QTemporaryDir in;
        QFile big(in.filePath("Long service loop.mov"));
        QVERIFY(big.open(QIODevice::WriteOnly));
        QVERIFY(big.resize(qint64(2) * 1024 * 1024 * 1024));   // sparse: fast to make, slow to copy
        big.close();

        QElapsedTimer sinceTick;
        qint64 longestGap = 0;
        QTimer tick;
        tick.setInterval(10);
        connect(&tick, &QTimer::timeout, this, [&] {
            longestGap = qMax(longestGap, sinceTick.restart());
        });
        QSignalSpy finished(m_media.get(), &MediaLibrary::importFinished);
        QVERIFY(m_media->importFiles({QUrl::fromLocalFile(big.fileName())}));
        sinceTick.start();
        tick.start();
        QTRY_VERIFY_WITH_TIMEOUT(!filesUnder(m_songs->library()->mediaPath(), ".partial").isEmpty(), 10'000);
        m_media->stopImport();
        QVERIFY(finished.wait(10'000));
        tick.stop();

        QVERIFY2(filesUnder(m_songs->library()->mediaPath(), "").isEmpty(),
                 qPrintable(filesUnder(m_songs->library()->mediaPath(), "").join('\n')));
        QVERIFY(m_media->assets().isEmpty());
        QVERIFY2(m_media->report().contains("stopped"), qPrintable(m_media->report()));
        QVERIFY2(longestGap < 1000, qPrintable(QString::number(longestGap)));   // measured: see the PR
        qInfo() << "longest GUI gap while copying" << longestGap << "ms";
    }

    // #97 review, second pass (L6): a thumbnail that can't be published is reported, and the
    // asset is still imported.
    void aThumbnailThatCantBeSavedIsAWarning()
    {
        QTemporaryDir in, outside;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::magenta);
        QVERIFY(image.save(in.filePath("Cross.png")));
        const QString media = m_songs->library()->mediaPath();
        QVERIFY(QDir().mkpath(media));
        QVERIFY(QFile::link(outside.path(), QDir(media).filePath("thumbs")));   // not the library's

        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Cross.png"))}));
        QVERIFY2(m_media->report().startsWith("Imported 1 file."), qPrintable(m_media->report()));
        QVERIFY2(m_media->report().contains("Cross.png: no thumbnail"), qPrintable(m_media->report()));
        QVERIFY(filesUnder(outside.path(), "").isEmpty());
        QVERIFY(asset("Cross.png").value("thumbnail").toUrl().isEmpty());
    }

    void searchAndDelete()
    {
        QTemporaryDir in;
        for (const char *name : {"Easter Sunrise.png", "Cross.png"}) {
            QImage image(8, 8, QImage::Format_RGB32);
            image.fill(QColor::fromRgb(QRandomGenerator::global()->generate()));
            QVERIFY(image.save(in.filePath(name)));
        }
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.path())}));
        QCOMPARE(m_media->assets().size(), 2);
        m_media->setSearch("sunrise");
        QCOMPARE(m_media->assets().size(), 1);
        const QString id = m_media->assets()[0].toMap().value("id").toString();
        const QString thumb = m_media->assets()[0].toMap().value("thumbnail").toUrl().toLocalFile();
        QCOMPARE(m_media->usedBy(id), QVariant(QStringList()));
        QVERIFY(m_media->removeAsset(id));
        QVERIFY(m_media->assets().isEmpty());
        QVERIFY(!QFile::exists(thumb));
        m_media->setSearch("");
        QCOMPARE(m_media->assets().size(), 1);
    }

    // #98: the resolver's snapshot follows imports, deletes, and the search doesn't narrow it.
    void theSnapshotFollowsTheLibrary()
    {
        QTemporaryDir in;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(in.filePath("Cross.png")));
        QCOMPARE(m_media->snapshot().folder, m_songs->library()->mediaPath());
        QVERIFY(m_media->snapshot().assets.isEmpty());
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Cross.png"))}));
        const QUuid id = QUuid::fromString(asset("Cross.png").value("id").toString());
        QVERIFY(checkMedia(m_media->snapshot(), id).ok());
        m_media->setSearch("nothing matches this");
        QVERIFY(checkMedia(m_media->snapshot(), id).ok());
        QVERIFY(m_media->removeAsset(id.toString(QUuid::WithoutBraces)));
        QCOMPARE(checkMedia(m_media->snapshot(), id).status, MediaStatus::UnknownId);
    }

    // #126 review: the live background's file isn't deleted from under the outputs.
    void anAssetInUseIsNotDeleted()
    {
        QTemporaryDir in;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(in.filePath("Cross.png")));
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Cross.png"))}));
        const QString id = asset("Cross.png").value("id").toString();
        bool live = true;
        m_media->addInUse([](const QUuid &) { return QString(); });   // another reason, which doesn't apply
        m_media->addInUse([&live, id](const QUuid &asset) {
            return live && asset == QUuid::fromString(id) ? QStringLiteral("it's the live background") : QString();
        });
        QVERIFY(!m_media->removeAsset(id));
        QVERIFY2(m_media->report().contains("live background"), qPrintable(m_media->report()));
        QVERIFY(checkMedia(m_media->snapshot(), QUuid::fromString(id)).ok());
        live = false;
        QVERIFY(m_media->removeAsset(id));
    }

    // #420: the media tile's Scaling menu saves the choice on the asset, and the media library
    // notifies the background player.
    void theScalingIsSavedAndAnnounced()
    {
        MediaStore store(*m_songs->library());
        MediaAsset portrait;
        portrait.contentHash = QString(64, 'c');
        portrait.file = mediaFileFor(portrait.contentHash, "jpg");
        portrait.originalName = "Baptism.jpg";
        QVERIFY(store.save(portrait).ok);
        const QString id = portrait.id.toString(QUuid::WithoutBraces);
        QSignalSpy announced(m_media.get(), &MediaLibrary::scalingChanged);

        QVERIFY(m_media->setScaling(id, "fit"));
        QCOMPARE(asset("Baptism.jpg").value("scaling"), QVariant("fit"));
        QCOMPARE(m_media->snapshot().assets.value(portrait.id).scaling, MediaAsset::Scaling::Fit);
        QCOMPARE(store.load(portrait.id)->scaling, MediaAsset::Scaling::Fit);
        QCOMPARE(announced.count(), 1);
        QCOMPARE(announced.first().at(0).value<QUuid>(), portrait.id);
        QCOMPARE(announced.first().at(1).value<MediaAsset::Scaling>(), MediaAsset::Scaling::Fit);

        // A failed save is reported and changes nothing. The save fails when another program holds the
        // library, the asset was deleted, or this build doesn't know the choice.
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(!m_media->setScaling(id, "fill"));
        }
        QVERIFY2(m_media->report().contains("Couldn't change the scaling of \"Baptism.jpg\" to fill: another program"),
                 qPrintable(m_media->report()));
        QVERIFY(!m_media->setScaling(QUuid::createUuid().toString(), "fill"));
        QVERIFY2(m_media->report().contains("no longer in the library"), qPrintable(m_media->report()));
        QVERIFY(!m_media->setScaling(id, "stretch"));
        QVERIFY2(m_media->report().contains("\"stretch\""), qPrintable(m_media->report()));
        QCOMPARE(asset("Baptism.jpg").value("scaling"), QVariant("fit"));
        QCOMPARE(store.load(portrait.id)->scaling, MediaAsset::Scaling::Fit);
        QCOMPARE(announced.count(), 1);
    }

    // #495: the media tile's Play Once item and the transport's loop button save the end action on
    // the asset. The media library notifies the background player, which applies it at once.
    void theEndActionIsSavedAndAnnounced()
    {
        // Videos don't import offscreen, so the test saves the row as an import would.
        MediaStore store(*m_songs->library());
        MediaAsset video;
        video.contentHash = QString(64, 'a');
        video.file = mediaFileFor(video.contentHash, "mp4");
        video.originalName = "Countdown.mp4";
        video.kind = MediaAsset::Kind::Video;
        QVERIFY(store.save(video).ok);
        const QString id = video.id.toString(QUuid::WithoutBraces);
        QSignalSpy announced(m_media.get(), &MediaLibrary::atEndChanged);

        QVERIFY(m_media->setAtEnd(id, "hold"));
        QCOMPARE(asset("Countdown.mp4").value("atEnd"), QVariant("hold"));
        QCOMPARE(m_media->snapshot().assets.value(video.id).atEnd, MediaAsset::AtEnd::Hold);
        QCOMPARE(store.load(video.id)->atEnd, MediaAsset::AtEnd::Hold);
        QCOMPARE(announced.count(), 1);
        QCOMPARE(announced.first().at(0).value<QUuid>(), video.id);
        QCOMPARE(announced.first().at(1).value<MediaAsset::AtEnd>(), MediaAsset::AtEnd::Hold);

        // A failed save is never silent. When another program holds the library, the report says so
        // and nothing changes.
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(!m_media->setAtEnd(id, "loop"));
        }
        QVERIFY2(m_media->report().contains("Couldn't change \"Countdown.mp4\" to loop: another program"),
                 qPrintable(m_media->report()));
        QCOMPARE(asset("Countdown.mp4").value("atEnd"), QVariant("hold"));
        QCOMPARE(announced.count(), 1);

        // Nothing changes either when the asset was deleted in the meantime.
        QVERIFY(!m_media->setAtEnd(QUuid::createUuid().toString(), "hold"));
        QVERIFY2(m_media->report().contains("no longer in the library"), qPrintable(m_media->report()));
        QCOMPARE(announced.count(), 1);

        // An end action this build doesn't know is refused, not stored.
        QVERIFY(!m_media->setAtEnd(id, "bounce"));
        QVERIFY2(m_media->report().contains("\"bounce\""), qPrintable(m_media->report()));
        QCOMPARE(store.load(video.id)->atEnd, MediaAsset::AtEnd::Hold);
        QCOMPARE(announced.count(), 1);
    }

    // #574: sets one still's length, or the length of every still in a playlist. It saves all or none.
    void stillLengthsAreSaved()
    {
        MediaStore store(*m_songs->library());
        QStringList ids;
        for (const char fill : {'a', 'b', 'c'}) {
            MediaAsset a;
            a.contentHash = QString(64, QLatin1Char(fill));
            a.kind = fill == 'c' ? MediaAsset::Kind::Video : MediaAsset::Kind::Image;
            a.file = mediaFileFor(a.contentHash, fill == 'c' ? "mp4" : "png");
            a.originalName = QLatin1Char(fill) + (fill == 'c' ? QStringLiteral(".mp4") : QStringLiteral(".png"));
            QVERIFY(store.save(a).ok);
            ids << a.id.toString(QUuid::WithoutBraces);
        }
        QSignalSpy changed(m_media.get(), &MediaLibrary::snapshotChanged);

        QVERIFY(m_media->setStillMs({ids[0], ids[1]}, 90'000));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(asset("a.png").value("stillMs").toLongLong(), 90'000);
        QCOMPARE(asset("b.png").value("details"), QVariant("stays 1:30"));
        QCOMPARE(asset("b.png").value("stillLength"), QVariant("1:30"));
        QVERIFY(m_media->setAtEnd(ids[2], "next"));
        QCOMPARE(asset("c.mp4").value("details"), QVariant("then next"));

        QVERIFY(!m_media->setStillMs({ids[0], ids[2]}, 5'000));
        QVERIFY2(m_media->report().contains("Couldn't change how long the stills stay up: Only a still"),
                 qPrintable(m_media->report()));
        QCOMPARE(asset("a.png").value("stillMs").toLongLong(), 90'000);
        {
            OtherProgram other(m_songs->library()->folder());
            QVERIFY(other.holdWriteLock());
            QVERIFY(!m_media->setStillMs({ids[0]}, 0));
        }
        QVERIFY2(m_media->report().contains("Couldn't change how long \"a.png\" stays up: another program"),
                 qPrintable(m_media->report()));
        QVERIFY(m_media->setStillMs({ids[0]}, 0));
        QCOMPARE(asset("a.png").value("details"), QVariant(""));
    }

    // Opening another library mid-import drops what's left for the old one.
    void switchingLibrariesStopsTheImport()
    {
        QTemporaryDir in, other;
        QFile big(in.filePath("Big.mov"));
        QVERIFY(big.open(QIODevice::WriteOnly) && big.resize(qint64(2) * 1024 * 1024 * 1024));
        big.close();
        const QString oldMedia = m_songs->library()->mediaPath();
        QSignalSpy finished(m_media.get(), &MediaLibrary::importFinished);
        QVERIFY(m_media->importFiles({QUrl::fromLocalFile(big.fileName())}));
        QVERIFY(m_songs->openLibrary(other.path()));
        QVERIFY(finished.wait(10'000));
        QVERIFY(m_media->assets().isEmpty());
        QVERIFY(filesUnder(oldMedia, "").isEmpty());
    }

    // #114: a file published while its save waits on another program's lock is removed when
    // the operator switches library or quits, rather than left in media/ with no row.
    void aFileWaitingToBeSavedIsRemovedOnSwitchOrQuit_data()
    {
        QTest::addColumn<bool>("quit");
        QTest::newRow("switch") << false;
        QTest::newRow("quit") << true;
    }
    void aFileWaitingToBeSavedIsRemovedOnSwitchOrQuit()
    {
        QFETCH(bool, quit);
        QTemporaryDir in, elsewhere;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::magenta);
        QVERIFY(image.save(in.filePath("Cross.png")));
        m_media->setLockWaitLimit(60'000);
        const QString media = m_songs->library()->mediaPath();
        OtherProgram other(m_songs->library()->folder());
        QVERIFY(other.holdWriteLock());
        QSignalSpy finished(m_media.get(), &MediaLibrary::importFinished);
        QVERIFY(m_media->importFiles({QUrl::fromLocalFile(in.filePath("Cross.png"))}));
        QTRY_VERIFY_WITH_TIMEOUT(m_media->importProgress().contains("Waiting for the library"), 5'000);
        QStringList published = filesUnder(media, "");
        published.removeIf([](const QString &f) { return f.contains("/.partial/"); });
        QCOMPARE(published.size(), 2);   // the file and its thumbnail, waiting for their row

        if (quit) {
            m_media.reset();
        } else {
            QVERIFY(m_songs->openLibrary(elsewhere.path()));
            QVERIFY(finished.count() == 1 || finished.wait(5'000));
        }
        QVERIFY(other.releaseLock());
        QVERIFY2(filesUnder(media, "").isEmpty(), qPrintable(filesUnder(media, "").join('\n')));
    }

    // #114: a crash between publishing and saving leaves a file no row uses. Opening the
    // library removes it, and keeps every file a row uses.
    void openingALibraryRemovesFilesNoRowUses()
    {
        QTemporaryDir in, elsewhere;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(in.filePath("Cross.png")));
        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Cross.png"))}));
        const QString folder = m_songs->library()->folder();
        const QString media = m_songs->library()->mediaPath();
        const QStringList kept = filesUnder(media, "");
        const QString orphanHash(64, QChar('e'));
        QVERIFY(QDir(media).mkpath(orphanHash.left(2)));
        const QString orphan = writeFile(QDir(media).filePath(mediaFileFor(orphanHash, "mov")), "left by a crash");
        const QString orphanThumb = writeFile(QDir(media).filePath(thumbnailFile(orphanHash)), "its thumbnail");
        QVERIFY(!orphan.isEmpty() && !orphanThumb.isEmpty());

        QVERIFY(m_songs->openLibrary(elsewhere.path()));
        QVERIFY(m_songs->openLibrary(folder));
        QVERIFY(!QFile::exists(orphan));
        QVERIFY(!QFile::exists(orphanThumb));
        QCOMPARE(filesUnder(media, ""), kept);
        QCOMPARE(m_media->assets().size(), 1);
    }

    // #351. A restore that a quit stopped leaves its staged copy of the library. Opening the
    // library removes that copy, as it removes stale partial copies.
    void openingTheLibraryRemovesARestoresLeftovers()
    {
        const QString folder = m_songs->library()->folder();
        QVERIFY(QDir().mkpath(folder + "/restore.partial"));
        const QString staged = writeFile(folder + "/restore.partial/library.sqlite", "a staged copy");
        QVERIFY(!staged.isEmpty());
        QVERIFY(m_songs->openLibrary(folder));
        QVERIFY(!QFileInfo::exists(folder + "/restore.partial"));
    }

    // #115: a worker stuck in a read that won't return (a stalled iCloud download, a dead
    // share) is left behind after Stop, so the operator can import again. When the read
    // finally returns, the worker removes what it copied.
    void aWorkerThatWontStopIsLeftBehind()
    {
        QTemporaryDir in;
        QImage image(8, 8, QImage::Format_RGB32);
        image.fill(Qt::darkGreen);
        QVERIFY(image.save(in.filePath("Stuck.png")));
        image.fill(Qt::darkRed);
        QVERIFY(image.save(in.filePath("Next.png")));
        QSemaphore release;
        std::atomic_int paused = 0;
        std::atomic_bool resumed = false;
        m_media->setAbandonAfter(200);
        m_media->setWorkerPause([&] {
            if (paused++ == 0) {   // only the first file of the first import
                release.acquire();
                resumed = true;
            }
        });
        const QString media = m_songs->library()->mediaPath();

        QSignalSpy finished(m_media.get(), &MediaLibrary::importFinished);
        QVERIFY(m_media->importFiles({QUrl::fromLocalFile(in.filePath("Stuck.png"))}));
        QTRY_VERIFY_WITH_TIMEOUT(paused == 1, 5'000);
        m_media->stopImport();
        QVERIFY(finished.wait(5'000));
        QVERIFY(!m_media->importing());
        QVERIFY2(m_media->report().contains("didn't respond"), qPrintable(m_media->report()));

        QVERIFY(importAndWait({QUrl::fromLocalFile(in.filePath("Next.png"))}));
        QVERIFY2(m_media->report().startsWith("Imported 1 file."), qPrintable(m_media->report()));

        release.release();
        QTRY_VERIFY_WITH_TIMEOUT(resumed, 5'000);
        QTRY_VERIFY_WITH_TIMEOUT(filesUnder(media, ".partial").isEmpty(), 5'000);
        QCOMPARE(m_media->assets().size(), 1);
        QTest::qWait(50);   // the abandoned thread deletes itself
    }
};

QTEST_MAIN(MediaImportTest)
#include "tst_mediaimport.moc"
