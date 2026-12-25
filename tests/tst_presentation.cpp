#include "library/library.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "otherprogram.h"
#include "live/liveitem.h"
#include "presentation/decksource.h"
#include "presentation/presentationjson.h"
#include "presentation/presentationstore.h"
#include "service/servicestore.h"
#include "song/songjson.h"
#include "song/songstore.h"
#include "unreadabletable.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimeZone>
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

// Slides written to media/.partial/ as a conversion leaves them, and a presentation made from them.
std::pair<Presentation, QStringList> partialSlides(Library &library, const QList<QByteArray> &contents)
{
    Presentation p;
    QStringList partials;
    for (const QByteArray &bytes : contents) {
        const PartialCopy c = writeToPartial(bytes, library.mediaPath(), QStringLiteral("png"));
        if (!c.ok())
            qFatal("couldn't write a partial slide");
        p.slides << slide(bytes);
        partials << c.path;
    }
    return {p, partials};
}

void writeFile(const QString &path, const QByteArray &bytes)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(bytes) != bytes.size())
        qFatal("couldn't write %s", qPrintable(path));
}

// Writes each slide's file into the media folder, as publishing would.
void writeSlideFiles(Library &library, const QList<PresentationSlide> &slides)
{
    for (const PresentationSlide &s : slides) {
        const QString path = QDir(library.mediaPath()).filePath(s.file);
        if (!QDir().mkpath(QFileInfo(path).path()))
            qFatal("couldn't make %s", qPrintable(path));
        writeFile(path, "png");
    }
}

// Saves a service dated `date` with one presentation item for each of `shown`.
QUuid saveServiceShowing(Library &library, const QString &title, QDate date, const QList<QUuid> &shown)
{
    Service s;
    s.title = title;
    s.date = date;
    for (const QUuid &id : shown) {
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Presentation;
        item.title = QStringLiteral("Deck");
        item.ref = id;
        s.items << item;
    }
    if (!ServiceStore(library).save(s).ok)
        qFatal("couldn't save the test service");
    return s.id;
}

void setModified(const QString &path, const QDateTime &time)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadWrite) || !f.setFileTime(time, QFileDevice::FileModificationTime))
        qFatal("couldn't set the time of %s", qPrintable(path));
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

    // The import keeps the deck's size and modified time, so a later change to the file shows
    // (#347). A presentation imported before #347 has no stamp.
    void theDecksStampIsSavedWithIt()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        QVERIFY(library);
        Presentation p;
        p.title = QStringLiteral("Sermon");
        p.sourcePath = QStringLiteral("/Users/someone/Sermon.pptx");
        p.sourceStamp = {123456, QDateTime(QDate(2026, 12, 13), QTime(9, 15, 30, 250), QTimeZone::UTC)};
        QCOMPARE(saveAlone(*library, p), QString());
        QCOMPARE(PresentationStore(*library).load(p.id)->sourceStamp, p.sourceStamp);

        Presentation old;
        old.title = QStringLiteral("Announcements");
        QCOMPARE(saveAlone(*library, old), QString());
        QVERIFY(PresentationStore(*library).load(old.id)->sourceStamp.isNull());
    }

    // An editor saving the deck changes its time, its size, or both (#347).
    void aDeckChangesWhenItsSizeOrTimeDoes()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("Sermon.pptx");
        writeFile(path, "first draft");
        const DeckStamp stamp = stampOf(path);
        QCOMPARE(stamp.size, 11);
        DeckSource source{QUuid::createUuid(), QUuid::createUuid(), QStringLiteral("Sermon"), path, stamp};
        QCOMPARE(deckState(source), DeckState::Unchanged);

        setModified(path, stamp.modified.addSecs(60));
        QCOMPARE(deckState(source), DeckState::Changed);

        writeFile(path, "second draft, longer");
        setModified(path, stamp.modified);
        QCOMPARE(deckState(source), DeckState::Changed);

        QVERIFY(QFile::remove(path));
        QVERIFY(stampOf(path).isNull());
        QCOMPARE(deckState(source), DeckState::Missing);
    }

    // A folder of slide images (#515) changes when an image in it is exported again, added or
    // removed. Other files don't count, so a .DS_Store that Finder writes isn't a change.
    void aSlideImageFolderChangesWhenItsImagesDo()
    {
        QTemporaryDir dir;
        const QString slide1 = dir.filePath("Slide1.png");
        const QString slide2 = dir.filePath("Slide2.png");
        writeFile(slide1, "red");
        writeFile(slide2, "blue");
        const DeckStamp stamp = stampOf(dir.path());
        QVERIFY(!stamp.isNull());
        DeckSource source{QUuid::createUuid(), QUuid::createUuid(), QStringLiteral("Sermon"), dir.path(), stamp};
        QCOMPARE(deckState(source), DeckState::Unchanged);

        writeFile(dir.filePath(".DS_Store"), "Finder's view settings");
        writeFile(dir.filePath("notes.txt"), "not a slide");
        QCOMPARE(deckState(source), DeckState::Unchanged);

        setModified(slide2, QFileInfo(slide2).lastModified().addSecs(60));   // exported again
        QCOMPARE(deckState(source), DeckState::Changed);
        source.imported = stampOf(dir.path());

        writeFile(dir.filePath("Slide3.png"), "green");
        QCOMPARE(deckState(source), DeckState::Changed);
        source.imported = stampOf(dir.path());

        QVERIFY(QFile::remove(slide1));
        QCOMPARE(deckState(source), DeckState::Changed);

        QVERIFY(QDir(dir.path()).removeRecursively());
        QCOMPARE(deckState(source), DeckState::Missing);
    }

    // With no stamp or no file name, whether the deck changed isn't known. A presentation imported
    // before #347 has no stamp.
    void aDeckWithNoStampOrPathIsUnknown()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("Sermon.pptx");
        writeFile(path, "deck");
        QCOMPARE(deckState(DeckSource{{}, {}, QStringLiteral("Sermon"), path, {}}), DeckState::Unknown);
        QCOMPARE(deckState(DeckSource{{}, {}, QStringLiteral("Sermon"), {}, stampOf(path)}), DeckState::Unknown);
    }

    // Re-import (#347) replaces a presentation's slides, deck file and stamp, and keeps its id,
    // title and created time, so the items that show it show the new slides.
    void replacingSlidesKeepsThePresentation()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        QVERIFY(library);
        Presentation p;
        p.title = QStringLiteral("Sermon");
        p.sourcePath = QStringLiteral("/Users/someone/Sermon.pptx");
        p.slides = {slide("one")};
        QCOMPARE(saveAlone(*library, p), QString());

        const auto [fresh, partials] = partialSlides(*library, {"two", "three"});
        Presentation again = fresh;
        again.title = QStringLiteral("Sermon (2)");
        again.sourcePath = QStringLiteral("/Users/someone/Sermon v2.pptx");
        again.sourceStamp = {42, QDateTime(QDate(2026, 12, 13), QTime(10, 0), QTimeZone::UTC)};
        const PresentationStore::Result r = PresentationStore(*library).replaceSlides(p.id, again, partials);
        QVERIFY2(r.ok, qPrintable(r.error));

        const std::optional<Presentation> loaded = PresentationStore(*library).load(p.id);
        QVERIFY(loaded);
        QCOMPARE(loaded->title, QStringLiteral("Sermon"));
        QCOMPARE(loaded->created, p.created);
        QCOMPARE(loaded->sourcePath, again.sourcePath);
        QCOMPARE(loaded->sourceStamp, again.sourceStamp);
        QCOMPARE(loaded->slides, fresh.slides);
        for (const PresentationSlide &s : loaded->slides)
            QVERIFY(QFile::exists(QDir(library->mediaPath()).filePath(s.file)));
    }

    // Nothing gets published for a presentation gone from the library, or for a library another
    // program holds. The caller keeps the copies, to drop them or try again.
    void replacingSlidesPublishesNothingWhenItCant()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        QVERIFY(library);
        const auto [fresh, partials] = partialSlides(*library, {"two"});
        PresentationStore::Result r = PresentationStore(*library).replaceSlides(QUuid::createUuid(), fresh, partials);
        QVERIFY(!r.ok);
        QVERIFY2(r.error.contains("aren't in the library"), qPrintable(r.error));
        QVERIFY(QFile::exists(partials[0]));

        Presentation p;
        p.title = QStringLiteral("Sermon");
        QCOMPARE(saveAlone(*library, p), QString());
        OtherProgram other(lib.path());
        QVERIFY(other.holdWriteLock());
        r = PresentationStore(*library).replaceSlides(p.id, fresh, partials);
        QVERIFY(!r.ok);
        QVERIFY(r.busy);
        QVERIFY(QFile::exists(partials[0]));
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

    // The library lists its presentations by title (#491). Each has its slide count, its first
    // slide as a thumbnail, and the number of services that show it.
    void theLibraryListsItsPresentations()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        Presentation sermon{.title = QStringLiteral("sermon"), .slides = {slide("one"), slide("two")}};
        Presentation kids{.title = QStringLiteral("Announcements"), .slides = {slide("three")}};
        QCOMPARE(saveAlone(*library, sermon), QString());
        QCOMPARE(saveAlone(*library, kids), QString());
        saveServiceShowing(*library, "Sunday", QDate(2026, 12, 20), {sermon.id});
        saveServiceShowing(*library, "Christmas", QDate(2026, 12, 24), {sermon.id, sermon.id});

        const QList<PresentationStore::Summary> list = PresentationStore(*library).list();
        QCOMPARE(list.size(), 2);
        QCOMPARE(list[0].id, kids.id);
        QCOMPARE(list[0].title, QStringLiteral("Announcements"));
        QCOMPARE(list[0].slideCount, 1);
        QCOMPARE(list[0].firstSlideFile, kids.slides[0].file);
        QCOMPARE(list[0].services, 0);
        QCOMPARE(list[1].id, sermon.id);
        QCOMPARE(list[1].slideCount, 2);
        QCOMPARE(list[1].firstSlideFile, sermon.slides[0].file);
        QCOMPARE(list[1].services, 2);
    }

    // Before deleting a presentation, the library names the services that show it, newest first
    // (#491).
    void aPresentationNamesTheServicesThatShowIt()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        Presentation sermon{.title = QStringLiteral("Sermon"), .slides = {slide("one")}};
        Presentation other{.title = QStringLiteral("Other"), .slides = {slide("two")}};
        QCOMPARE(saveAlone(*library, sermon), QString());
        QCOMPARE(saveAlone(*library, other), QString());
        saveServiceShowing(*library, "Sunday", QDate(2026, 12, 20), {sermon.id});
        saveServiceShowing(*library, "Christmas", QDate(2026, 12, 24), {sermon.id, sermon.id});
        saveServiceShowing(*library, "Youth", QDate(2026, 12, 22), {other.id});

        const PresentationStore store(*library);
        QCOMPARE(store.usedBy(sermon.id), (QStringList{"Christmas", "Sunday"}));
        QCOMPARE(store.usedBy(other.id), QStringList{"Youth"});
        QCOMPARE(store.usedBy(QUuid::createUuid()), QStringList());
    }

    // #609. A failed read must not look as if no service shows the presentation.
    void aFailedReadIsntAnUnusedPresentation()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        Presentation sermon{.title = QStringLiteral("Sermon"), .slides = {slide("one")}};
        QCOMPARE(saveAlone(*library, sermon), QString());
        saveServiceShowing(*library, "Sunday", QDate(2026, 12, 20), {sermon.id});
        QVERIFY(UnreadableTable(library->database(), "service").hide());
        QCOMPARE(PresentationStore(*library).usedBy(sermon.id), std::nullopt);
    }

    // Deleting a presentation deletes its slides' files, unless another presentation or a
    // media asset stores the same file (#491).
    void deletingAPresentationDeletesTheSlideFilesNothingElseUses()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        Presentation sermon{.title = QStringLiteral("Sermon"),
                            .slides = {slide("one"), slide("blank"), slide("blank"), slide("shared"), slide("logo")}};
        Presentation other{.title = QStringLiteral("Other"), .slides = {slide("shared")}};
        QCOMPARE(saveAlone(*library, sermon), QString());
        QCOMPARE(saveAlone(*library, other), QString());
        writeSlideFiles(*library, sermon.slides);
        MediaAsset logo{{}, sermon.slides[4].contentHash, sermon.slides[4].file, "Logo.png", MediaAsset::Kind::Image,
                        0, 0, 0, 0, {}, {}};
        QVERIFY(MediaStore(*library).save(logo).ok);
        const auto exists = [&](const PresentationSlide &s) {
            return QFile::exists(QDir(library->mediaPath()).filePath(s.file));
        };

        PresentationStore store(*library);
        const PresentationStore::Result r = store.remove({sermon.id, QUuid::createUuid()});
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(!store.load(sermon.id));
        QVERIFY(!exists(sermon.slides[0]));
        QVERIFY(!exists(sermon.slides[1]));
        QVERIFY(exists(sermon.slides[3]));   // Other's
        QVERIFY(exists(sermon.slides[4]));   // the logo's
        QCOMPARE(store.load(other.id)->slides, other.slides);
        QCOMPARE(store.list().size(), 1);
    }

    // A delete never waits for another program's lock. When the lock is held, it deletes no rows
    // and no files.
    void aBusyLibraryDeletesNoPresentation()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        Presentation sermon{.title = QStringLiteral("Sermon"), .slides = {slide("one")}};
        QCOMPARE(saveAlone(*library, sermon), QString());
        writeSlideFiles(*library, sermon.slides);
        OtherProgram other(lib.path());
        QVERIFY(other.holdWriteLock());

        const PresentationStore::Result r = PresentationStore(*library).remove({sermon.id});
        QVERIFY(!r.ok);
        QVERIFY(r.busy);
        QVERIFY(PresentationStore(*library).load(sermon.id));
        QVERIFY(QFile::exists(QDir(library->mediaPath()).filePath(sermon.slides[0].file)));
    }

    // #607. When it can't tell whether a media asset uses a slide's file, it keeps the file.
    void aFailedReferenceCheckKeepsTheSlideFiles()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        Presentation sermon{.title = QStringLiteral("Sermon"), .slides = {slide("one")}};
        QCOMPARE(saveAlone(*library, sermon), QString());
        writeSlideFiles(*library, sermon.slides);
        QVERIFY(QSqlQuery(library->database()).exec("ALTER TABLE media_asset RENAME TO unreadable"));

        const PresentationStore::Result r = PresentationStore(*library).remove({sermon.id});
        QVERIFY2(r.ok, qPrintable(r.error));
        QVERIFY(!PresentationStore(*library).load(sermon.id));
        QVERIFY(QFile::exists(QDir(library->mediaPath()).filePath(sermon.slides[0].file)));
    }

    // Deleting the unused presentations decides which are unused in the same transaction as the
    // delete (#491). The presentation passed as `keep`, the live one, stays even when unused.
    void unusedPresentationsAreDeletedExceptTheOneToKeep()
    {
        QTemporaryDir lib;
        auto library = Library::open(lib.path()).library;
        Presentation shown{.title = QStringLiteral("Shown"), .slides = {slide("one")}};
        Presentation old{.title = QStringLiteral("Old"), .slides = {slide("two")}};
        Presentation older{.title = QStringLiteral("Older"), .slides = {slide("three")}};
        Presentation live{.title = QStringLiteral("Live"), .slides = {slide("four")}};
        for (Presentation *p : {&shown, &old, &older, &live})
            QCOMPARE(saveAlone(*library, *p), QString());
        writeSlideFiles(*library, old.slides);
        saveServiceShowing(*library, "Sunday", QDate(2026, 12, 20), {shown.id});

        PresentationStore store(*library);
        const PresentationStore::Result r = store.removeUnused(live.id);
        QVERIFY2(r.ok, qPrintable(r.error));
        QCOMPARE(r.removed, 2);
        QStringList left;
        for (const PresentationStore::Summary &s : store.list())
            left << s.title;
        QCOMPARE(left, (QStringList{"Live", "Shown"}));
        QVERIFY(!QFile::exists(QDir(library->mediaPath()).filePath(old.slides[0].file)));

        QCOMPARE(store.removeUnused({}).removed, 1);
        QCOMPARE(store.list().size(), 1);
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

    // #352. An export writes presentations as JSON, and its import (#540) reads them back whole
    // with the deck's stamp, so a changed deck still shows after the round trip (#347).
    void aPresentationRoundTripsThroughJson()
    {
        Presentation p;
        p.id = QUuid::createUuid();
        p.title = QStringLiteral("Advent 3");
        p.sourcePath = QStringLiteral("/Users/pastor/Sermon.pptx");
        p.sourceStamp = DeckStamp{48213, QDateTime(QDate(2026, 12, 18), QTime(22, 15, 3, 250), QTimeZone::UTC)};
        p.slides = {slide("one"), slide("two")};
        p.slides[1].notes = QStringLiteral("Read Isaiah 9");
        p.created = QDateTime(QDate(2026, 12, 18), QTime(22, 16), QTimeZone::UTC);
        p.updated = p.created.addSecs(60);

        const PresentationJsonResult read = presentationFromJson(presentationToJson(p));

        QVERIFY2(read.presentation, qPrintable(read.error));
        QCOMPARE(*read.presentation, p);
    }

    void aDeckStampThatIsntKnownStaysUnknown()
    {
        Presentation p;
        p.id = QUuid::createUuid();
        p.title = QStringLiteral("Old deck");
        const PresentationJsonResult read = presentationFromJson(presentationToJson(p));
        QVERIFY2(read.presentation, qPrintable(read.error));
        QVERIFY(read.presentation->sourceStamp.isNull());
    }

    void presentationJsonThatNamesAFileOutsideTheMediaFolderIsRefused()
    {
        Presentation p;
        p.title = QStringLiteral("Bad");
        p.slides = {slide("one")};
        p.slides[0].file = QStringLiteral("../../etc/passwd");
        const PresentationJsonResult read = presentationFromJson(presentationToJson(p));
        QVERIFY(!read.presentation);
        QVERIFY2(read.error.contains("slide 1"), qPrintable(read.error));
    }

    void presentationJsonFromANewerVisualisIsRefused()
    {
        const PresentationJsonResult read =
            presentationFromJson(R"({"format": "visualis-presentation", "version": 2, "title": "x", "slides": []})");
        QVERIFY(!read.presentation);
        QCOMPARE(read.error, QStringLiteral("made by a newer Visualis"));
        QVERIFY(!presentationFromJson(R"({"format": "visualis-song", "version": 1, "title": "x"})").presentation);
        QVERIFY(!presentationFromJson("not json").presentation);
    }
};

QTEST_GUILESS_MAIN(PresentationTest)
#include "tst_presentation.moc"
