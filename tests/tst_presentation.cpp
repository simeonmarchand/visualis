#include "library/library.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "presentation/presentationstore.h"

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

// Saves `p` in a transaction of its own, as the publish step does inside the service's.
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

        // Saving again replaces the slides: a re-import with one slide fewer.
        p.title = QStringLiteral("Sermon, part 2");
        p.slides.removeLast();
        QCOMPARE(saveAlone(*library, p), QString());
        QCOMPARE(PresentationStore(*library).load(p.id)->slides, p.slides);
        QCOMPARE(PresentationStore(*library).load(p.id)->title, p.title);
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

        // One written by hand (or by a later version gone wrong) loads with no file to open.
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
    // presentation_slide, not media_asset, and must survive it.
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

    // An image imported into the media library with the same bytes as a slide shares its
    // file. Deleting the asset must leave the file for the slide.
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
};

QTEST_GUILESS_MAIN(PresentationTest)
#include "tst_presentation.moc"
