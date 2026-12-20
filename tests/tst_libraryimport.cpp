#include "library/libraryimport.h"
#include "library/libraryexport.h"
#include "library/library.h"
#include "media/mediafiles.h"
#include "media/mediastore.h"
#include "presentation/presentationstore.h"
#include "service/servicestore.h"
#include "song/songstore.h"
#include "template/overrides.h"
#include "template/templatestore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

using namespace visualis;

namespace {

const QDateTime kNow(QDate(2026, 12, 20), QTime(9, 15, 0), QTimeZone::UTC);

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QString sha256Of(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

// A library in a temporary folder, with helpers that add items the way the app does.
struct TestLibrary {
    QTemporaryDir dir;
    std::unique_ptr<Library> library = Library::open(dir.path()).library;

    Song addSong(const QString &title, const BackgroundRef &background = {}, const QUuid &artwork = {})
    {
        Song s;
        s.title = title;
        Group verse{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, {QStringLiteral("line one"), QStringLiteral("line two")}};
        verse.defaultBackground = background;
        QJsonObject slide;
        overrides::setBackground(slide, background);
        verse.slideOverrides = {slide, {}};
        s.groups = {verse};
        s.defaultBackground = background;
        s.artwork = artwork;
        SongStore(*library).saveAlone(s, Library::Transaction::Lock::Wait);
        return s;
    }
    Template addTemplate(const QString &name, const BackgroundRef &background = {})
    {
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = name;
        t.background = background;
        TemplateStore(*library).save(t, TemplateStore::Lock::Wait);
        return t;
    }
    // Stores a media file the way an import does, and adds its asset row.
    MediaAsset addMedia(const QByteArray &bytes, const QString &extension, const QString &originalName)
    {
        MediaAsset a;
        a.contentHash = sha256Of(bytes);
        a.file = mediaFileFor(a.contentHash, extension);
        a.originalName = originalName;
        a.kind = extension == u"mp4" ? MediaAsset::Kind::Video : MediaAsset::Kind::Image;
        a.width = 1920;
        a.height = 1080;
        if (a.kind == MediaAsset::Kind::Video) {
            a.durationMs = 61000;
            a.frameRate = 29.97;
            a.codec = QStringLiteral("H.264");
            a.atEnd = MediaAsset::AtEnd::Hold;
        }
        writeFile(library->mediaPath() + u'/' + a.file, bytes);
        MediaStore(*library).save(a);
        return a;
    }
    Presentation addPresentation(const QString &title, const QList<QByteArray> &slides)
    {
        Presentation p;
        p.title = title;
        p.sourcePath = QStringLiteral("/Users/pastor/Sermon.pptx");
        for (const QByteArray &bytes : slides) {
            const QString hash = sha256Of(bytes);
            const QString file = mediaFileFor(hash, QStringLiteral("png"));
            writeFile(library->mediaPath() + u'/' + file, bytes);
            p.slides << PresentationSlide{hash, file, QSize(1280, 720), QStringLiteral("notes")};
        }
        Library::Transaction tx(*library);
        PresentationStore(*library).write(p);
        tx.commit();
        return p;
    }
    // A service showing `song`, then `media`, with `background` as its default and the media
    // item's.
    Service addService(const QString &title, const Song &song, const MediaAsset &media, const BackgroundRef &background)
    {
        Service s;
        s.title = title;
        s.date = QDate(2026, 12, 27);
        s.defaultBackground = background;
        ServiceItem songItem;
        songItem.kind = ServiceItem::Kind::Song;
        songItem.title = song.title;
        songItem.ref = song.id;
        overrides::setBackground(songItem.overrides, background);
        ServiceItem mediaItem;
        mediaItem.kind = ServiceItem::Kind::Media;
        mediaItem.title = media.originalName;
        mediaItem.ref = media.id;
        s.items = {songItem, mediaItem};
        ServiceStore(*library).save(s, Library::Transaction::Lock::Wait);
        return s;
    }
    // Exports the library into `parent` and returns the export's folder.
    QString exportTo(const QString &parent) const
    {
        const LibraryExportResult r = exportLibrary(library->databasePath(), library->mediaPath(), parent, kNow);
        return r.ok() ? r.folder : QString();
    }
    bool hasMediaFile(const QString &file) const { return QFileInfo(library->mediaPath() + u'/' + file).isFile(); }
};

// Changes the manifest of the export in `folder` with `edit`.
void writeManifest(const QString &folder, const std::function<void(QJsonObject &)> &edit)
{
    const QString path = folder + "/library.visualis-export.json";
    QJsonObject manifest = QJsonDocument::fromJson(readAll(path)).object();
    edit(manifest);
    QVERIFY(writeFile(path, QJsonDocument(manifest).toJson()));
}

} // namespace

class LibraryImportTest : public QObject
{
    Q_OBJECT

private slots:
    void anExportImportsWholeIntoAnEmptyLibrary()
    {
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        const MediaAsset art = from.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art.jpg"));
        const BackgroundRef snowBg = BackgroundRef::media(snow.id);
        const Template tmpl = from.addTemplate(QStringLiteral("Christmas Lyrics"), snowBg);
        const Song song = from.addSong(QStringLiteral("Silent Night"), snowBg, art.id);
        const Presentation deck = from.addPresentation(QStringLiteral("Advent 3"), {"slide one", "slide two"});
        const Service service = from.addService(QStringLiteral("Christmas Eve"), song, snow, snowBg);
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        QVERIFY(!exported.isEmpty());
        TestLibrary to;

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY2(result.problems.isEmpty(), qPrintable(result.problems.join(u'\n')));
        QCOMPARE(result.imported, (LibraryImportCounts{1, 1, 1, 1, 2}));
        QCOMPARE(result.alreadyThere, LibraryImportCounts{});
        const MediaStore media(*to.library);
        QCOMPARE(media.load(snow.id)->contentHash, snow.contentHash);
        QCOMPARE(media.load(snow.id)->atEnd, MediaAsset::AtEnd::Hold);
        QCOMPARE(media.load(art.id)->originalName, QStringLiteral("Art.jpg"));
        QCOMPARE(readAll(to.library->mediaPath() + u'/' + snow.file), QByteArray("snow video"));
        QCOMPARE(TemplateStore(*to.library).load(tmpl.id)->background, snowBg);
        const std::optional<Song> s = SongStore(*to.library).load(song.id);
        QVERIFY(s);
        QCOMPARE(s->groups, song.groups);
        QCOMPARE(s->artwork, art.id);
        QCOMPARE(s->defaultBackground, snowBg);
        const std::optional<Presentation> p = PresentationStore(*to.library).load(deck.id);
        QVERIFY(p);
        QCOMPARE(p->slides, deck.slides);
        QVERIFY(to.hasMediaFile(deck.slides[1].file));
        const std::optional<Service> sv = ServiceStore(*to.library).load(service.id);
        QVERIFY(sv);
        QCOMPARE(sv->items, service.items);
        QCOMPARE(sv->defaultBackground, snowBg);
    }

    void aFolderWithoutTheManifestIsRefusedAndNothingIsImported()
    {
        TestLibrary from;
        from.addSong(QStringLiteral("Silent Night"));
        from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        // An export that stopped before its last file, the manifest.
        QVERIFY(QFile::remove(exported + "/library.visualis-export.json"));
        TestLibrary to;

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY(result.error.contains("isn't a finished library export"));
        QCOMPARE(result.imported, LibraryImportCounts{});
        QVERIFY(SongStore(*to.library).titles().isEmpty());
        QVERIFY(MediaStore(*to.library).list().isEmpty());
        QCOMPARE(QDir(to.library->mediaPath()).entryList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot), QStringList{});
    }

    void anExportFromANewerVisualisIsRefused()
    {
        TestLibrary from;
        from.addSong(QStringLiteral("Silent Night"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        writeManifest(exported, [](QJsonObject &m) { m["version"] = 2; });
        TestLibrary to;

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY(result.error.contains("newer version of Visualis"));
        QVERIFY(SongStore(*to.library).titles().isEmpty());
    }

    void aManifestOfAnotherFormatIsRefused()
    {
        TestLibrary from;
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        writeManifest(exported, [](QJsonObject &m) { m["format"] = "visualis-song"; });
        TestLibrary to;

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY(result.error.contains("can't be read as a library export"));
    }

    void importingTheSameExportAgainSkipsEverythingAndChangesNothing()
    {
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        from.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art.jpg"));
        const BackgroundRef snowBg = BackgroundRef::media(snow.id);
        from.addTemplate(QStringLiteral("Christmas Lyrics"), snowBg);
        Song song = from.addSong(QStringLiteral("Silent Night"), snowBg);
        from.addPresentation(QStringLiteral("Advent 3"), {"slide one"});
        Service service = from.addService(QStringLiteral("Christmas Eve"), song, snow, snowBg);
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        TestLibrary to;
        QVERIFY(importLibrary(exported, *to.library).ok());
        // Edited since the first import: a second import mustn't undo the edits.
        song = *SongStore(*to.library).load(song.id);
        song.groups[0].slides[0] = QStringLiteral("edited");
        QVERIFY(SongStore(*to.library).saveAlone(song, Library::Transaction::Lock::Wait).ok);
        service = *ServiceStore(*to.library).load(service.id);
        service.title = QStringLiteral("Christmas Eve, edited");
        QVERIFY(ServiceStore(*to.library).save(service, Library::Transaction::Lock::Wait).ok);

        const LibraryImportResult again = importLibrary(exported, *to.library);

        QVERIFY2(again.ok(), qPrintable(again.error));
        QVERIFY2(again.problems.isEmpty(), qPrintable(again.problems.join(u'\n')));
        QCOMPARE(again.imported, LibraryImportCounts{});
        QCOMPARE(again.alreadyThere, (LibraryImportCounts{1, 1, 1, 1, 2}));
        QCOMPARE(SongStore(*to.library).load(song.id)->groups[0].slides[0], QStringLiteral("edited"));
        QCOMPARE(ServiceStore(*to.library).load(service.id)->title, QStringLiteral("Christmas Eve, edited"));
        QCOMPARE(SongStore(*to.library).titles().size(), 1);
    }
};

QTEST_GUILESS_MAIN(LibraryImportTest)
#include "tst_libraryimport.moc"
