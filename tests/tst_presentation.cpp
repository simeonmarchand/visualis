#include "library/library.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "live/liveitem.h"
#include "presentation/presentationstore.h"
#include "song/songjson.h"
#include "song/songstore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

PresentationSlide slide(const QByteArray &bytes)
{
    const QString hash = sha256(bytes);
    return {hash, mediaFileFor(hash, QStringLiteral("png")), QSize(1920, 1080)};
}

// Saves `p` in its own transaction, as the publish step does inside the service's transaction.
QString saveAlone(Library &library, Presentation &p)
{
    Library::Transaction tx(library, Library::Transaction::Lock::NowOrBusy);
    if (!tx.ok())
        return tx.error();
    if (const QString error = PresentationStore(library).write(p); !error.isEmpty())
        return error;
    return tx.commit();
}

} // namespace

class PresentationTest : public QObject
{
    Q_OBJECT

private slots:
    void storeSavesAndLoadsAPresentationWithItsSlidesInOrder()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        QVERIFY(library);
        Presentation p;
        p.title = QStringLiteral("Sermon");
        p.sourcePath = QStringLiteral("/Users/someone/Sermon.pptx");
        p.slides = {slide("one"), slide("two"), slide("three")};
        QCOMPARE(saveAlone(*library, p), QString());
        QVERIFY(!p.id.isNull());
        QVERIFY(p.created.isValid());

        const std::optional<Presentation> loaded = PresentationStore(*library).load(p.id);
        QVERIFY(loaded);
        QCOMPARE(loaded->title, QStringLiteral("Sermon"));
        QCOMPARE(loaded->sourcePath, p.sourcePath);
        QCOMPARE(loaded->slides, p.slides);
        QVERIFY(!PresentationStore(*library).load(QUuid::createUuid()));

        // Saving again replaces the slides. This simulates a re-import with one slide fewer.
        p.title = QStringLiteral("Sermon, part 2");
        p.slides.removeLast();
        QCOMPARE(saveAlone(*library, p), QString());
        QCOMPARE(PresentationStore(*library).load(p.id)->slides, p.slides);
        QCOMPARE(PresentationStore(*library).load(p.id)->title, p.title);
    }

    // The presentation keeps each slide's speaker notes with it, for the stage display (#346).
    void eachSlidesNotesAreSavedWithIt()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        QVERIFY(library);
        Presentation p;
        p.title = QStringLiteral("Sermon");
        p.slides = {slide("one"), slide("two")};
        p.slides[0].notes = QStringLiteral("Open with the story\nthen read John 3");
        QCOMPARE(saveAlone(*library, p), QString());
        const std::optional<Presentation> loaded = PresentationStore(*library).load(p.id);
        QVERIFY(loaded);
        QCOMPARE(loaded->slides.value(0).notes, QStringLiteral("Open with the story\nthen read John 3"));
        QCOMPARE(loaded->slides.value(1).notes, QString());
    }

    void aSlideWhoseFileIsntItsHashsIsRefused()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        Presentation p;
        p.title = QStringLiteral("Sermon");
        PresentationSlide bad = slide("one");
        bad.file = QStringLiteral("../../etc/passwd");
        p.slides = {bad};
        QVERIFY(!saveAlone(*library, p).isEmpty());

        // A row written by hand, or by a buggy later version, loads with no file to open.
        p.slides = {slide("one")};
        QCOMPARE(saveAlone(*library, p), QString());
        QSqlQuery q(library->database());
        QVERIFY(q.exec("UPDATE presentation_slide SET file = '/etc/passwd'"));
        const std::optional<Presentation> loaded = PresentationStore(*library).load(p.id);
        QCOMPARE(loaded->slides.size(), 1);
        QCOMPARE(loaded->slides[0].file, QString());
        QCOMPARE(loaded->slides[0].contentHash, p.slides[0].contentHash);
    }

    // The sweep after a crash (#114) removes files no row uses. A slide's PNG has a row in
    // presentation_slide, not media_asset, and must survive the sweep.
    void theMediaSweepKeepsSlideFiles()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        Presentation p;
        p.title = QStringLiteral("Sermon");
        p.slides = {slide("one"), slide("two")};
        QCOMPARE(saveAlone(*library, p), QString());
        const QString orphan = slide("orphan").file;
        for (const QString &file : {p.slides[0].file, p.slides[1].file, orphan}) {
            QVERIFY(QDir(library->mediaPath()).mkpath(QFileInfo(file).path()));
            QFile f(QDir(library->mediaPath()).filePath(file));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("png");
        }

        const std::optional<QSet<QString>> inUse = MediaStore(*library).contentHashes();
        QVERIFY(inUse);
        QCOMPARE(*inUse, (QSet<QString>{p.slides[0].contentHash, p.slides[1].contentHash}));
        removeUnusedMediaFiles(library->mediaPath(), *inUse);
        QVERIFY(QFile::exists(QDir(library->mediaPath()).filePath(p.slides[0].file)));
        QVERIFY(QFile::exists(QDir(library->mediaPath()).filePath(p.slides[1].file)));
        QVERIFY(!QFile::exists(QDir(library->mediaPath()).filePath(orphan)));
        QVERIFY(MediaStore(*library).isReferenced(p.slides[0].file));
    }

    // An image imported into the media library with the same bytes as a slide shares the
    // slide's file. Deleting the asset must leave the file for the slide.
    void deletingAMediaAssetKeepsAFileASlideUses()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        Presentation p;
        p.title = QStringLiteral("Sermon");
        p.slides = {slide("same bytes")};
        QCOMPARE(saveAlone(*library, p), QString());
        const QString path = QDir(library->mediaPath()).filePath(p.slides[0].file);
        QVERIFY(QDir().mkpath(QFileInfo(path).path()));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("same bytes");
        f.close();

        MediaStore media(*library);
        MediaAsset a{{}, p.slides[0].contentHash, p.slides[0].file, "Slide.png", MediaAsset::Kind::Image, 0, 0, 0, 0, {}, {}};
        QVERIFY(media.save(a).ok);
        QVERIFY(media.remove(a.id).ok);
        QVERIFY(QFile::exists(path));
    }

    // Only a presentation's own song shows an image. A song file can name an image in its slide
    // images or as an override, but that can't put a local file on the audience screen.
    // SongStore doesn't store the images with the song, and an override key isn't an image.
    void aSongFileCantCarryASlideImageIntoTheLibrary()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        const QByteArray file = R"({"format": "visualis-song", "version": 1, "title": "Joy",
            "groups": [{"label": "Verse 1", "slides": ["Joy to the world", "Let earth receive"],
                        "slideOverrides": [{"image": "/etc/secret.png"}, {}],
                        "slideImages": ["/etc/secret.png", ""]}]})";
        const SongJsonResult read = songFromJson(file);
        QVERIFY2(read.song, qPrintable(read.error));
        QCOMPARE(read.song->groups[0].slideImages, (QStringList{"/etc/secret.png", ""}));   // as the journal needs

        Song song = *read.song;
        SongStore store(*library);
        QVERIFY(store.saveAlone(song, Library::Transaction::Lock::NowOrBusy).ok);
        const std::optional<Song> stored = store.load(song.id);
        QVERIFY(stored);
        QCOMPARE(stored->groups[0].slideImages, QStringList());
        const LiveItem live = liveSong(*stored, {}, templateSet({}), {});
        QCOMPARE(live.slides[0].content->image, QString());
    }
};

QTEST_GUILESS_MAIN(PresentationTest)
#include "tst_presentation.moc"
