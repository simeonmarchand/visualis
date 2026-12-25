#include "library/itemexport.h"
#include "library/libraryexport.h"
#include "library/libraryfiles.h"
#include "library/library.h"
#include "live/macro.h"
#include "live/prop.h"
#include "live/savedliststore.h"
#include "live/slidelabel.h"
#include "live/songusagestore.h"
#include "live/stagemessage.h"
#include "live/stagetimer.h"
#include "media/mediafiles.h"
#include "media/mediaplaylist.h"
#include "media/mediastore.h"
#include "presentation/presentationstore.h"
#include "service/servicejson.h"
#include "service/servicestore.h"
#include "song/songjson.h"
#include "song/songstore.h"
#include "template/overrides.h"
#include "template/templatejson.h"
#include "template/templatestore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>
#include <memory>

using namespace visualis;

namespace {

const QDateTime kNow(QDate(2026, 12, 19), QTime(10, 30, 15), QTimeZone::UTC);

QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

QJsonObject readObject(const QString &path)
{
    return QJsonDocument::fromJson(readAll(path)).object();
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
}

QString sha256Of(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

// The files in `folder` and below, relative to it, sorted.
QStringList filesIn(const QString &folder)
{
    QStringList out;
    QDirIterator it(folder, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext())
        out << QDir(folder).relativeFilePath(it.next());
    out.sort();
    return out;
}

struct TestLibrary {
    QTemporaryDir dir;
    std::unique_ptr<Library> library = Library::open(dir.path()).library;

    Song addSong(const QString &title, const QStringList &slides = {QStringLiteral("line")})
    {
        Song s;
        s.title = title;
        s.groups = {Group{QUuid::createUuid(), QStringLiteral("Verse 1"), {}, slides}};
        SongStore(*library).saveAlone(s, Library::Transaction::Lock::Wait);
        return s;
    }
    Service addService(const QString &title, QDate date)
    {
        Service s;
        s.title = title;
        s.date = date;
        ServiceItem header;
        header.kind = ServiceItem::Kind::Header;
        header.title = QStringLiteral("Worship");
        s.items = {header};
        ServiceStore(*library).save(s, Library::Transaction::Lock::Wait);
        return s;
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
            a.scaling = MediaAsset::Scaling::Fit;
        } else {
            a.stillMs = 10'000;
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
            p.slides << PresentationSlide{hash, file, QSize(1280, 720), QStringLiteral("notes for ") + QString::fromUtf8(bytes)};
        }
        Library::Transaction tx(*library);
        PresentationStore(*library).write(p);
        tx.commit();
        return p;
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
    void save(Song &song) { SongStore(*library).saveAlone(song, Library::Transaction::Lock::Wait); }
    void save(Service &service) { ServiceStore(*library).save(service, Library::Transaction::Lock::Wait); }
    LibraryExportResult exportTo(const QString &parent, const std::atomic_bool *stop = nullptr) const
    {
        return exportLibrary(library->databasePath(), library->mediaPath(), parent, kNow, stop);
    }
    LibraryExportResult exportOnly(const ExportItem &item, const QString &parent) const
    {
        return exportLibrary(library->databasePath(), library->mediaPath(), parent, kNow, nullptr, item);
    }
};

ExportItem exportItem(const Service &s) { return {ExportItem::Kind::Service, s.id, s.title}; }
ExportItem exportItem(const Song &s) { return {ExportItem::Kind::Song, s.id, s.title}; }
ExportItem exportItem(const Presentation &p) { return {ExportItem::Kind::Presentation, p.id, p.title}; }
ExportItem exportItem(const Template &t) { return {ExportItem::Kind::Template, t.id, t.name}; }

ServiceItem serviceItem(ServiceItem::Kind kind, const QString &title, const QUuid &ref = {})
{
    ServiceItem item;
    item.kind = kind;
    item.title = title;
    item.ref = ref;
    return item;
}

// Adds items to a library and returns the one to export with what it should need.
struct NeedsCase {
    ExportItem item;
    ItemNeeds needs;   // the sets and the problems
};
using MakeNeedsCase = std::function<NeedsCase(TestLibrary &)>;

} // namespace

class LibraryExportTest : public QObject
{
    Q_OBJECT

private slots:
    void songsAreWrittenAsSongFiles()
    {
        TestLibrary lib;
        QVERIFY(lib.library);
        const Song song = lib.addSong(QStringLiteral("Amazing Grace"), {QStringLiteral("Amazing grace\nhow sweet")});
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.songs, 1);
        const SongJsonResult read = songFromJson(readAll(result.folder + "/songs/Amazing Grace.visualis-song.json"));
        QVERIFY2(read.song, qPrintable(read.error));
        QCOMPARE(read.song->id, song.id);
        QCOMPARE(read.song->groups.value(0).slides, QStringList{"Amazing grace\nhow sweet"});
    }

    void servicesAreWrittenAsServiceFilesNamedByDateAndTitle()
    {
        TestLibrary lib;
        const Service service = lib.addService(QStringLiteral("Sunday"), QDate(2026, 12, 20));
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.services, 1);
        const ServiceJsonResult read =
            serviceFromJson(readAll(result.folder + "/services/2026-12-20 Sunday.visualis-service.json"));
        QVERIFY2(read.service, qPrintable(read.error));
        QCOMPARE(read.service->id, service.id);
        QCOMPARE(read.service->items.value(0).title, QStringLiteral("Worship"));
    }

    void onlyTheLibrarysOwnTemplatesAreWritten()
    {
        TestLibrary lib;
        Template t = builtInLyricsTemplate();
        t.id = QUuid();
        t.name = QStringLiteral("Christmas Lyrics");
        QVERIFY(TemplateStore(*lib.library).save(t, TemplateStore::Lock::Wait).ok);
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.templates, 1);
        QCOMPARE(filesIn(result.folder + "/templates"), QStringList{"Christmas Lyrics.visualis-template.json"});
        const TemplateJsonResult read = templateFromJson(readAll(result.folder + "/templates/Christmas Lyrics.visualis-template.json"));
        QVERIFY2(read.tmpl, qPrintable(read.error));
        QCOMPARE(read.tmpl->id, t.id);
    }

    void stageMessagesAreWrittenInOneFile()
    {
        TestLibrary lib;
        QTemporaryDir out;
        const LibraryExportResult none = lib.exportTo(out.path());
        QVERIFY2(none.ok(), qPrintable(none.error));
        QVERIFY(!QFile::exists(none.folder + "/stage-messages.json"));

        const StageMessageList messages{{QUuid::createUuid(), "Wrap up", 0}, {QUuid::createUuid(), "Slower", 30}};
        QVERIFY(lib.library->setSetting(kStageMessagesSetting, savedListToJson(savedStageMessages(), messages)).ok());
        QTemporaryDir second;
        const LibraryExportResult result = lib.exportTo(second.path());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(result.problems.isEmpty());
        QCOMPARE(result.stageMessages, 2);
        QCOMPARE(savedListFromJson(savedStageMessages(), QString::fromUtf8(readAll(result.folder + "/stage-messages.json"))).items,
                 messages);
    }

    void propsAreWrittenInOneFile()
    {
        TestLibrary lib;
        QTemporaryDir out;
        const LibraryExportResult none = lib.exportTo(out.path());
        QVERIFY2(none.ok(), qPrintable(none.error));
        QVERIFY(!QFile::exists(none.folder + "/props.json"));

        const PropList props{{.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE"},
                             {.id = QUuid::createUuid(), .name = "Logo", .kind = PropKind::Picture, .media = QUuid::createUuid()}};
        QVERIFY(lib.library->setSetting(kPropsSetting, savedListToJson(savedProps(), props)).ok());
        QTemporaryDir second;
        const LibraryExportResult result = lib.exportTo(second.path());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.props, 2);
        QCOMPARE(savedListFromJson(savedProps(), QString::fromUtf8(readAll(result.folder + "/props.json"))).items, props);
    }

    void macrosAreWrittenInOneFile()
    {
        TestLibrary lib;
        QTemporaryDir out;
        const LibraryExportResult none = lib.exportTo(out.path());
        QVERIFY2(none.ok(), qPrintable(none.error));
        QVERIFY(!QFile::exists(none.folder + "/macros.json"));

        const MacroList macros{{.id = QUuid::createUuid(), .name = "Sermon", .steps = {{"show_black"}, {"goto_slide", 2}}}};
        QVERIFY(lib.library->setSetting(kMacrosSetting, savedListToJson(savedMacros(), macros)).ok());
        QTemporaryDir second;
        const LibraryExportResult result = lib.exportTo(second.path());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.macros, 1);
        QCOMPARE(savedListFromJson(savedMacros(), QString::fromUtf8(readAll(result.folder + "/macros.json"))).items, macros);
    }

    void stageTimersAreWrittenInOneFile()
    {
        TestLibrary lib;
        QTemporaryDir out;
        const LibraryExportResult none = lib.exportTo(out.path());
        QVERIFY2(none.ok(), qPrintable(none.error));
        QVERIFY(!QFile::exists(none.folder + "/stage-timers.json"));

        const SavedListKind<StageTimer> &kind = savedStageTimers();
        const QList<StageTimer> timers{{QUuid::createUuid(), "Sermon", StageTimer::Kind::Countdown, 1800, {}, {}},
                                       {QUuid::createUuid(), "Service", StageTimer::Kind::Until, 300, QTime(10, 30), {}}};
        QVERIFY(lib.library->setSetting(kind.setting, savedListToJson(kind, timers)).ok());
        QTemporaryDir second;
        const LibraryExportResult result = lib.exportTo(second.path());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY(result.problems.isEmpty());
        QCOMPARE(result.stageTimers, 2);
        QCOMPARE(savedListFromJson(kind, QString::fromUtf8(readAll(result.folder + "/stage-timers.json"))).items, timers);
    }

    // A library that never saved a list exports the built-in labels (#405). An emptied list writes no file.
    void slideLabelsAreWrittenInOneFile()
    {
        const SavedListKind<SlideLabel> &kind = savedSlideLabels();
        TestLibrary lib;
        QTemporaryDir out;
        const LibraryExportResult builtIn = lib.exportTo(out.path());
        QVERIFY2(builtIn.ok() && builtIn.problems.isEmpty(), qPrintable(builtIn.error));
        QCOMPARE(builtIn.slideLabels, 4);
        QCOMPARE(savedListFromJson(kind, QString::fromUtf8(readAll(builtIn.folder + "/slide-labels.json"))).items,
                 builtInSlideLabels());

        QVERIFY(lib.library->setSetting(kind.setting, savedListToJson(kind, {})).ok());
        QTemporaryDir second;
        const LibraryExportResult none = lib.exportTo(second.path());
        QVERIFY2(none.ok(), qPrintable(none.error));
        QCOMPARE(none.slideLabels, 0);
        QVERIFY(!QFile::exists(none.folder + "/slide-labels.json"));
    }

    // Media playlists (#419) list files by id. The export leaves out a file deleted from the library.
    void mediaPlaylistsAreWrittenInOneFile()
    {
        const SavedListKind<MediaPlaylist> &kind = savedMediaPlaylists();
        TestLibrary lib;
        QTemporaryDir out;
        const LibraryExportResult none = lib.exportTo(out.path());
        QVERIFY2(none.ok(), qPrintable(none.error));
        QCOMPARE(none.mediaPlaylists, 0);
        QVERIFY(!QFile::exists(none.folder + "/media-playlists.json"));

        const MediaAsset snow = lib.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        const MediaAsset art = lib.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art.jpg"));
        MediaPlaylist loops{QUuid::createUuid(), "Loops", {snow.id, QUuid::createUuid(), art.id}, {}};
        const MediaPlaylist empty{QUuid::createUuid(), "Christmas", {}, {}};
        QVERIFY(lib.library->setSetting(kind.setting, savedListToJson(kind, {loops, empty})).ok());
        QTemporaryDir second;
        const LibraryExportResult result = lib.exportTo(second.path());
        QVERIFY2(result.ok() && result.problems.isEmpty(), qPrintable(result.error + result.problems.join('\n')));
        QCOMPARE(result.mediaPlaylists, 2);
        loops.media = {snow.id, art.id};
        QCOMPARE(savedListFromJson(kind, QString::fromUtf8(readAll(result.folder + "/media-playlists.json"))).items,
                 (QList<MediaPlaylist>{loops, empty}));
    }

    // A failed read of the library's files says nothing about which are gone, so the playlists keep theirs.
    void aFailedReadOfTheMediaDoesntEmptyThePlaylists()
    {
        const SavedListKind<MediaPlaylist> &kind = savedMediaPlaylists();
        TestLibrary lib;
        const MediaPlaylist loops{QUuid::createUuid(), "Loops", {QUuid::createUuid()}, {}};
        QVERIFY(lib.library->setSetting(kind.setting, savedListToJson(kind, {loops})).ok());
        QVERIFY(QSqlQuery(lib.library->database()).exec("ALTER TABLE media_asset RENAME TO media_asset_gone"));
        QTemporaryDir out;
        const LibraryExportResult result = lib.exportTo(out.path());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(savedListFromJson(kind, QString::fromUtf8(readAll(result.folder + "/media-playlists.json"))).items,
                 QList<MediaPlaylist>{loops});
    }

    // A newer version may have stored an entry in a form this one can't read. The export has it as stored,
    // for that version to import, also when it's the only one.
    void entriesThisVersionCantReadAreExportedAsStored()
    {
        const QByteArray newer = R"([{"id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a11","media":{"files":[]},"name":"Newer"}])";
        TestLibrary lib;
        QVERIFY(lib.library->setSetting(savedMediaPlaylists().setting, newer).ok());
        QVERIFY(lib.library->setSetting(savedSlideLabels().setting, R"([{"name":"No id"}])").ok());
        QTemporaryDir out;
        const LibraryExportResult result = lib.exportTo(out.path());
        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.mediaPlaylists, 0);
        // Each list has a line on what was skipped, and one that says it's in the export after all.
        QCOMPARE(result.problems.size(), 4);
        QCOMPARE(result.problems.filter("are in the export as stored").size(), 2);
        QCOMPARE(readAll(result.folder + "/media-playlists.json"), newer);
        QCOMPARE(readAll(result.folder + "/slide-labels.json"), QByteArray(R"([{"name":"No id"}])"));
    }

    // An entry is exported as it was recorded, even when its song and service are gone. The report
    // takes a missing CCLI number from the library's song, but the entry itself still has none.
    void songUsageEntriesAreWrittenInOneFileAsRecorded()
    {
        TestLibrary lib;
        QTemporaryDir out;
        const LibraryExportResult none = lib.exportTo(out.path());
        QVERIFY2(none.ok(), qPrintable(none.error));
        QVERIFY(!QFile::exists(none.folder + "/song-usage.json"));

        Song joy = lib.addSong("Joy to the World");
        joy.credits.ccliNumber = "24016";
        QVERIFY(SongStore(*lib.library).saveAlone(joy, Library::Transaction::Lock::Wait).ok);
        const QDateTime nine(QDate(2026, 12, 20), QTime(9, 0), QTimeZone::UTC);
        const SongUsage inLibrary{QUuid("11111111-1111-4111-8111-111111111111"), nine, nine.addSecs(3600), nine.date(), {},
                                  {.id = joy.id, .title = "Joy"}};
        const SongUsage deleted{QUuid("22222222-2222-4222-8222-222222222222"), nine.addSecs(60), nine.addSecs(60), nine.date(), {},
                                {.id = QUuid("33333333-3333-4333-8333-333333333333"),
                                 .service = QUuid("44444444-4444-4444-8444-444444444444"),
                                 .title = "Noel", .authors = "Traditional", .ccliNumber = "999"}};
        QVERIFY(addSongUsage(*lib.library, {inLibrary, deleted}).ok());
        QTemporaryDir second;
        const LibraryExportResult result = lib.exportTo(second.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QVERIFY2(result.problems.isEmpty(), qPrintable(result.problems.join('\n')));
        QCOMPARE(result.songUsage, 2);
        const QJsonObject manifest = readObject(result.folder + "/library.visualis-export.json");
        QCOMPARE(manifest["counts"]["songUsage"].toInt(), 2);
        const QJsonArray entries = QJsonDocument::fromJson(readAll(result.folder + "/song-usage.json")).array();
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries[0]["songId"].toString(), joy.id.toString(QUuid::WithoutBraces));
        QCOMPARE(entries[0]["ccliNumber"].toString(), QString());
        QCOMPARE(entries[0]["lastShownAt"].toString(), QString("2026-12-20T10:00:00.000Z"));
        QCOMPARE(entries[1].toObject(),
                 (QJsonObject{{"id", "22222222-2222-4222-8222-222222222222"},
                              {"shownAt", "2026-12-20T09:01:00.000Z"},
                              {"lastShownAt", "2026-12-20T09:01:00.000Z"},
                              {"day", "2026-12-20"},
                              {"serviceId", "44444444-4444-4444-8444-444444444444"},
                              {"songId", "33333333-3333-4333-8333-333333333333"},
                              {"title", "Noel"},
                              {"authors", "Traditional"},
                              {"ccliNumber", "999"}}));
    }

    void presentationsAreWrittenWithTheirSlides()
    {
        TestLibrary lib;
        const Presentation p = lib.addPresentation(QStringLiteral("Advent 3"), {"slide one", "slide two"});
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.presentations, 1);
        const QJsonObject o = readObject(result.folder + "/presentations/Advent 3.visualis-presentation.json");
        QCOMPARE(o.value("format").toString(), QStringLiteral("visualis-presentation"));
        QCOMPARE(o.value("version").toInt(), 1);
        QCOMPARE(QUuid::fromString(o.value("id").toString()), p.id);
        QCOMPARE(o.value("title").toString(), QStringLiteral("Advent 3"));
        QCOMPARE(o.value("sourcePath").toString(), QStringLiteral("/Users/pastor/Sermon.pptx"));
        const QJsonArray slides = o.value("slides").toArray();
        QCOMPARE(slides.size(), 2);
        const QJsonObject second = slides.at(1).toObject();
        QCOMPARE(second.value("file").toString(), mediaFileFor(sha256Of("slide two"), "png"));
        QCOMPARE(second.value("width").toInt(), 1280);
        QCOMPARE(second.value("height").toInt(), 720);
        QCOMPARE(second.value("notes").toString(), QStringLiteral("notes for slide two"));
        QCOMPARE(readAll(result.folder + "/media/" + second.value("file").toString()), QByteArray("slide two"));
    }

    void mediaAssetsAreListedAndTheirFilesCopied()
    {
        TestLibrary lib;
        const MediaAsset video = lib.addMedia("video bytes", "mp4", "Snow.mp4");
        lib.addMedia("image bytes", "jpg", "Candles.jpg");
        // A thumbnail is made again from its video, and a stray file belongs to no asset.
        writeFile(lib.library->mediaPath() + u'/' + thumbnailFile(video.contentHash), "thumb");
        writeFile(lib.library->mediaPath() + u'/' + mediaFileFor(sha256Of("stray"), "jpg"), "stray");
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.media, 2);
        QStringList expected{mediaFileFor(sha256Of("video bytes"), "mp4"), mediaFileFor(sha256Of("image bytes"), "jpg")};
        expected.sort();
        QCOMPARE(filesIn(result.folder + "/media"), expected);
        QCOMPARE(readAll(result.folder + "/media/" + video.file), QByteArray("video bytes"));

        const QJsonObject listed = readObject(result.folder + "/media.json");
        QCOMPARE(listed.value("format").toString(), QStringLiteral("visualis-media"));
        QCOMPARE(listed.value("version").toInt(), 1);
        const QJsonArray assets = listed.value("assets").toArray();
        QCOMPARE(assets.size(), 2);
        // Sorted by original name, as the library lists them.
        QCOMPARE(assets.at(0).toObject().value("originalName").toString(), QStringLiteral("Candles.jpg"));
        const QJsonObject v = assets.at(1).toObject();
        QCOMPARE(QUuid::fromString(v.value("id").toString()), video.id);
        QCOMPARE(v.value("hash").toString(), sha256Of("video bytes"));
        QCOMPARE(v.value("file").toString(), video.file);
        QCOMPARE(v.value("kind").toString(), QStringLiteral("video"));
        QCOMPARE(v.value("width").toInt(), 1920);
        QCOMPARE(v.value("height").toInt(), 1080);
        QCOMPARE(v.value("durationMs").toInteger(), 61000);
        QCOMPARE(v.value("frameRate").toDouble(), 29.97);
        QCOMPARE(v.value("codec").toString(), QStringLiteral("H.264"));
        QCOMPARE(v.value("endAction").toString(), QStringLiteral("hold"));
        QCOMPARE(v.value("scaling").toString(), QStringLiteral("fit"));
        QCOMPARE(assets.at(0).toObject().value("stillMs").toInteger(), 10'000);
        QVERIFY(QDateTime::fromString(v.value("created").toString(), Qt::ISODateWithMs).isValid());
    }

    void aMissingMediaFileIsReportedAndTheRestExported()
    {
        TestLibrary lib;
        const MediaAsset gone = lib.addMedia("gone bytes", "jpg", "Gone.jpg");
        lib.addMedia("kept bytes", "jpg", "Kept.jpg");
        QVERIFY(QFile::remove(lib.library->mediaPath() + u'/' + gone.file));
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(filesIn(result.folder + "/media"), QStringList{mediaFileFor(sha256Of("kept bytes"), "jpg")});
        QCOMPARE(result.problems.size(), 1);
        QVERIFY2(result.problems.first().contains("Gone.jpg"), qPrintable(result.problems.first()));
        // The report counts what was exported; the manifest counts what media.json lists.
        QCOMPARE(result.media, 1);
        const QJsonObject counts = readObject(result.folder + "/library.visualis-export.json").value("counts").toObject();
        QCOMPARE(counts.value("media").toInt(), 2);
    }

    void aDamagedMediaFileIsReportedAndTheRestExported()
    {
        TestLibrary lib;
        const MediaAsset damaged = lib.addMedia("damaged bytes", "jpg", "Damaged.jpg");
        lib.addMedia("kept bytes", "jpg", "Kept.jpg");
        QVERIFY(writeFile(lib.library->mediaPath() + u'/' + damaged.file, "not what its name says"));
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(filesIn(result.folder + "/media"), QStringList{mediaFileFor(sha256Of("kept bytes"), "jpg")});
        QCOMPARE(result.problems.size(), 1);
        QVERIFY2(result.problems.first().contains("Damaged.jpg"), qPrintable(result.problems.first()));
        QCOMPARE(result.media, 1);
    }

    // A file the library can't read (its permissions, an iCloud file not downloaded, a bad
    // sector) is the library's problem, like a missing one: it's reported and the rest exported.
    void anUnreadableMediaFileIsReportedAndTheRestExported()
    {
        TestLibrary lib;
        const MediaAsset locked = lib.addMedia("locked bytes", "jpg", "Locked.jpg");
        lib.addMedia("kept bytes", "jpg", "Kept.jpg");
        const QString path = lib.library->mediaPath() + u'/' + locked.file;
        QVERIFY(QFile::setPermissions(path, QFileDevice::Permissions()));
        auto restore = qScopeGuard([&] { QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner); });
        if (QFile f(path); f.open(QIODevice::ReadOnly))
            QSKIP("this user can read a file without permissions");
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(filesIn(result.folder + "/media"), QStringList{mediaFileFor(sha256Of("kept bytes"), "jpg")});
        QCOMPARE(result.problems.size(), 1);
        QVERIFY2(result.problems.first().contains("Locked.jpg"), qPrintable(result.problems.first()));
        QCOMPARE(result.media, 1);
    }

    // The export fails on a destination error and reports a source error (above), so the media
    // copy must tell them apart. A destination that can't be written stands in for a full disk.
    void aMediaCopyTellsAFailedDestinationFromAFailedSource()
    {
        QTemporaryDir from, to;
        const QString file = mediaFileFor(sha256Of("bytes"), "jpg");
        QVERIFY(writeFile(from.filePath(file), "bytes"));
        const QList<MediaFile> media{{file, 5}, {mediaFileFor(sha256Of("gone"), "jpg"), 4}};
        QVERIFY(QFile::setPermissions(to.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner));
        auto restore = qScopeGuard([&] { QFile::setPermissions(to.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner); });
        if (QFile f(to.filePath("probe")); f.open(QIODevice::WriteOnly))
            QSKIP("this user can write into a read-only folder");

        QList<std::pair<QString, bool>> failed;   // file, from the source
        copyMedia(media, from.path(), to.path(), true, nullptr, [&](const MediaFile &m, const QString &, bool sourceFailed) {
            failed << std::pair{m.file, sourceFailed};
            return true;
        });

        QCOMPARE(failed, (QList<std::pair<QString, bool>>{{media[0].file, false}, {media[1].file, true}}));
    }

    void cancellingWhileSongsAreWrittenStopsBeforeTheNext()
    {
        TestLibrary lib;
        lib.addSong(QStringLiteral("Amazing Grace"));
        QTemporaryDir out;
        const std::atomic_bool stop = true;

        const SongExportReport report = exportSongs(*std::make_unique<SongStore>(*lib.library), out.path(), &stop);

        QVERIFY(report.cancelled);
        QVERIFY(report.written.isEmpty());
    }

    // APFS treats the composed and decomposed forms of a name as one file, so two titles that
    // differ only in form must not share a name.
    void titlesInEitherUnicodeFormGetTheirOwnFiles()
    {
        TestLibrary lib;
        const QString composed = QStringLiteral("Caf\u00e9");
        lib.addSong(composed);
        lib.addSong(composed.normalized(QString::NormalizationForm_D));
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.songs, 2);
        QCOMPARE(QDir(result.folder + "/songs").entryList(QDir::Files).size(), 2);
    }

    void theManifestIsWrittenWithCounts()
    {
        TestLibrary lib;
        lib.addSong(QStringLiteral("Amazing Grace"));
        lib.addSong(QStringLiteral("Be Thou My Vision"));
        lib.addService(QStringLiteral("Sunday"), QDate(2026, 12, 20));
        lib.addMedia("image bytes", "jpg", "Candles.jpg");
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(QFileInfo(result.folder).fileName(),
                 "Visualis Library " + kNow.toLocalTime().toString("yyyy-MM-dd HHmmss"));
        const QJsonObject m = readObject(result.folder + "/library.visualis-export.json");
        QCOMPARE(m.value("format").toString(), QStringLiteral("visualis-library-export"));
        QCOMPARE(m.value("version").toInt(), 1);
        QCOMPARE(QDateTime::fromString(m.value("created").toString(), Qt::ISODateWithMs), kNow);
        QCOMPARE(m.value("schemaVersion").toInt(), Library::latestVersion());
        const QJsonObject counts = m.value("counts").toObject();
        QCOMPARE(counts.value("songs").toInt(), 2);
        QCOMPARE(counts.value("services").toInt(), 1);
        QCOMPARE(counts.value("templates").toInt(), 0);
        QCOMPARE(counts.value("presentations").toInt(), 0);
        QCOMPARE(counts.value("media").toInt(), 1);
    }

    void aSecondExportTheSameSecondGetsItsOwnFolder()
    {
        TestLibrary lib;
        QTemporaryDir out;
        const LibraryExportResult first = lib.exportTo(out.path());
        const LibraryExportResult second = lib.exportTo(out.path());
        QVERIFY2(second.ok(), qPrintable(second.error));
        QVERIFY(first.folder != second.folder);
        QCOMPARE(QFileInfo(second.folder).fileName(), QFileInfo(first.folder).fileName() + " 2");
    }

    void sameTitlesGetNumberedFileNames()
    {
        TestLibrary lib;
        lib.addService(QStringLiteral("Sunday"), QDate(2026, 12, 20));
        lib.addService(QStringLiteral("Sunday"), QDate(2026, 12, 20));
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(filesIn(result.folder + "/services"),
                 (QStringList{"2026-12-20 Sunday (2).visualis-service.json", "2026-12-20 Sunday.visualis-service.json"}));
    }

    void aCancelledExportLeavesNothing()
    {
        TestLibrary lib;
        lib.addSong(QStringLiteral("Amazing Grace"));
        QTemporaryDir out;
        const std::atomic_bool stop = true;

        const LibraryExportResult result = lib.exportTo(out.path(), &stop);

        QVERIFY(result.cancelled);
        QVERIFY(!result.ok());
        QCOMPARE(filesIn(out.path()), QStringList());
        QCOMPARE(QDir(out.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList());
    }

    void aMissingFolderIsAnErrorAndIsntCreated()
    {
        TestLibrary lib;
        QTemporaryDir out;
        const QString missing = out.filePath("Unplugged Drive");

        const LibraryExportResult result = lib.exportTo(missing);

        QVERIFY(!result.ok());
        QVERIFY2(result.error.contains("Unplugged Drive"), qPrintable(result.error));
        QVERIFY(!QFileInfo::exists(missing));
    }

    void anEmptyLibraryExportsJustTheManifestAndTheBuiltInLabels()
    {
        TestLibrary lib;
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportTo(out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(filesIn(result.folder), (QStringList{"library.visualis-export.json", "media.json", "slide-labels.json"}));
        QVERIFY(result.problems.isEmpty());
    }

    // #430. One row per place where an item refers to another, and the cases around them.
    void anItemNeedsWhatItRefersTo_data()
    {
        using Kind = ServiceItem::Kind;
        QTest::addColumn<MakeNeedsCase>("make");
        const auto row = [](const char *name, const MakeNeedsCase &make) { QTest::newRow(name) << make; };

        row("a service's song", [](TestLibrary &lib) {
            const Song song = lib.addSong("Song");
            Service s{.title = "Sunday", .items = {serviceItem(Kind::Song, "Song", song.id)}};
            lib.save(s);
            return NeedsCase{exportItem(s), {.services = {s.id}, .songs = {song.id}}};
        });
        row("a service's presentation", [](TestLibrary &lib) {
            const Presentation deck = lib.addPresentation("Sermon", {"slide"});
            Service s{.title = "Sunday", .items = {serviceItem(Kind::Presentation, "Sermon", deck.id)}};
            lib.save(s);
            return NeedsCase{exportItem(s), {.services = {s.id}, .presentations = {deck.id}}};
        });
        row("a service's media item", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("clip", "mp4", "Clip.mp4");
            Service s{.title = "Sunday", .items = {serviceItem(Kind::Media, "Clip", asset.id)}};
            lib.save(s);
            return NeedsCase{exportItem(s), {.services = {s.id}, .media = {asset.id}}};
        });
        row("a service's default background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            Service s{.title = "Sunday", .defaultBackground = BackgroundRef::media(asset.id)};
            lib.save(s);
            return NeedsCase{exportItem(s), {.services = {s.id}, .media = {asset.id}}};
        });
        row("a service item's own template and background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Template t = lib.addTemplate("Readings");
            ServiceItem item = serviceItem(Kind::Scripture, "John 3:16");
            overrides::setTemplate(item.overrides, t.id);
            overrides::setBackground(item.overrides, BackgroundRef::media(asset.id));
            Service s{.title = "Sunday", .items = {item}};
            lib.save(s);
            return NeedsCase{exportItem(s), {.services = {s.id}, .templates = {t.id}, .media = {asset.id}}};
        });
        row("a song's template", [](TestLibrary &lib) {
            const Template t = lib.addTemplate("Lyrics");
            Song song = lib.addSong("Song");
            song.defaultTemplate = t.id;
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}, .templates = {t.id}}};
        });
        row("a song's background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            Song song = lib.addSong("Song");
            song.defaultBackground = BackgroundRef::media(asset.id);
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}, .media = {asset.id}}};
        });
        row("a song's artwork", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("cover", "png", "Cover.png");
            Song song = lib.addSong("Song");
            song.artwork = asset.id;
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}, .media = {asset.id}}};
        });
        row("a group's background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            Song song = lib.addSong("Song");
            song.groups[0].defaultBackground = BackgroundRef::media(asset.id);
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}, .media = {asset.id}}};
        });
        row("a slide's own template and background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Template t = lib.addTemplate("Bridge");
            Song song = lib.addSong("Song", {"one", "two"});
            song.groups[0].fitSlideOverrides();
            overrides::setTemplate(song.groups[0].slideOverrides[1], t.id);
            overrides::setBackground(song.groups[0].slideOverrides[1], BackgroundRef::media(asset.id));
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}, .templates = {t.id}, .media = {asset.id}}};
        });
        row("a presentation", [](TestLibrary &lib) {
            const Presentation deck = lib.addPresentation("Sermon", {"slide"});
            return NeedsCase{exportItem(deck), {.presentations = {deck.id}}};
        });
        row("a template's background", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Template t = lib.addTemplate("Lyrics", BackgroundRef::media(asset.id));
            return NeedsCase{exportItem(t), {.templates = {t.id}, .media = {asset.id}}};
        });
        row("through a song and its template, and only once each", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Template t = lib.addTemplate("Lyrics", BackgroundRef::media(asset.id));
            Song song = lib.addSong("Song");
            song.defaultTemplate = t.id;
            song.defaultBackground = BackgroundRef::media(asset.id);
            lib.save(song);
            const ServiceItem item = serviceItem(Kind::Song, "Song", song.id);
            Service s{.title = "Sunday", .items = {item, item}};
            lib.save(s);
            return NeedsCase{exportItem(s),
                             {.services = {s.id}, .songs = {song.id}, .templates = {t.id}, .media = {asset.id}}};
        });
        row("no media for a color, no file for a built-in template", [](TestLibrary &lib) {
            Song song = lib.addSong("Song");
            song.defaultTemplate = builtInLyricsTemplateId();
            song.defaultBackground = BackgroundRef::solid("#112233");
            lib.save(song);
            return NeedsCase{exportItem(song), {.songs = {song.id}}};
        });
        row("nothing that it doesn't refer to", [](TestLibrary &lib) {
            lib.addSong("Another song");
            lib.addTemplate("Another template");
            lib.addMedia("other", "png", "Other.png");
            lib.addPresentation("Another deck", {"slide"});
            lib.addService("Another service", QDate(2026, 12, 13));
            const Song song = lib.addSong("Song");
            return NeedsCase{exportItem(song), {.songs = {song.id}}};
        });
        row("what is gone is reported and the rest listed", [](TestLibrary &lib) {
            const MediaAsset asset = lib.addMedia("sky", "png", "Sky.png");
            const Song gone = lib.addSong("Gone");
            Song song = lib.addSong("Song", {"one", "two"});
            song.defaultTemplate = QUuid::createUuid();
            song.defaultBackground = BackgroundRef::media(asset.id);
            song.artwork = QUuid::createUuid();
            song.groups[0].defaultBackground = BackgroundRef::media(QUuid::createUuid());
            song.groups[0].fitSlideOverrides();
            overrides::setTemplate(song.groups[0].slideOverrides[1], QUuid::createUuid());
            lib.save(song);
            Service s{.title = "Sunday", .items = {serviceItem(Kind::Song, "Gone", gone.id),
                                                   serviceItem(Kind::Song, "Song", song.id),
                                                   serviceItem(Kind::Media, "Clip", QUuid::createUuid())}};
            lib.save(s);
            SongStore(*lib.library).remove(gone.id);
            return NeedsCase{exportItem(s),
                             {.services = {s.id}, .songs = {song.id}, .media = {asset.id},
                              .problems = {"Service \"Sunday\", \"Gone\": what it shows is no longer in the library",
                                           "Song \"Song\": its template is no longer in the library",
                                           "Song \"Song\": its artwork is no longer in the library",
                                           "Song \"Song\", Verse 1: its background is no longer in the library",
                                           "Song \"Song\", Verse 1, slide 2: its template is no longer in the library",
                                           "Service \"Sunday\", \"Clip\": what it shows is no longer in the library"}}};
        });
    }
    void anItemNeedsWhatItRefersTo()
    {
        QFETCH(MakeNeedsCase, make);
        TestLibrary lib;
        const auto [item, expected] = make(lib);

        const ItemNeeds needs = itemNeeds(*lib.library, item);

        QCOMPARE(needs.error, QString());
        QCOMPARE(needs.services, expected.services);
        QCOMPARE(needs.songs, expected.songs);
        QCOMPARE(needs.presentations, expected.presentations);
        QCOMPARE(needs.templates, expected.templates);
        QCOMPARE(needs.media, expected.media);
        QCOMPARE(needs.problems, expected.problems);
    }

    void anItemThatIsGoneIsAnErrorThatNamesIt()
    {
        TestLibrary lib;
        const Song song = lib.addSong("Amazing Grace");
        QVERIFY(SongStore(*lib.library).remove(song.id).ok);

        const ItemNeeds needs = itemNeeds(*lib.library, exportItem(song));

        QCOMPARE(needs.error, QStringLiteral("the song \"Amazing Grace\" is no longer in the library, or can't be read"));
        QVERIFY(needs.songs.isEmpty());
    }

    void exportingOneSongWritesItAndWhatItUsesAndNothingElse()
    {
        TestLibrary lib;
        const MediaAsset sky = lib.addMedia("sky", "png", "Sky.png");
        const Template lyrics = lib.addTemplate("Lyrics", BackgroundRef::media(sky.id));
        Song song = lib.addSong("Amazing Grace");
        song.defaultTemplate = lyrics.id;
        lib.save(song);
        lib.addSong("Another song");
        lib.addTemplate("Another template");
        lib.addPresentation("Another deck", {"slide"});
        lib.addService("Another service", QDate(2026, 12, 20));
        const MediaAsset other = lib.addMedia("other", "png", "Other.png");
        const Prop logo{.id = QUuid::createUuid(), .name = "Logo", .kind = PropKind::Picture, .media = other.id};
        QVERIFY(lib.library->setSetting(kPropsSetting, savedListToJson(savedProps(), {logo})).ok());
        QVERIFY(lib.library->setSetting(kStageMessagesSetting, savedListToJson(savedStageMessages(), {{QUuid::createUuid(), "Wrap up", 0}})).ok());
        QVERIFY(addSongUsage(*lib.library, {{QUuid::createUuid(), kNow, kNow, kNow.date(), {}, {.id = song.id, .title = song.title}}}).ok());
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportOnly(exportItem(song), out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.problems, QStringList());
        QCOMPARE(filesIn(result.folder), (QStringList{"library.visualis-export.json", "media.json", "media/" + sky.file,
                                                      "songs/Amazing Grace.visualis-song.json",
                                                      "templates/Lyrics.visualis-template.json"}));
        const QJsonObject manifest = readObject(result.folder + "/library.visualis-export.json");
        QCOMPARE(manifest["format"].toString(), QStringLiteral("visualis-library-export"));
        QCOMPARE(manifest["version"].toInt(), 1);
        QCOMPARE(manifest["counts"].toObject(),
                 (QJsonObject{{"songs", 1}, {"services", 0}, {"templates", 1}, {"presentations", 0}, {"media", 1},
                              {"mediaPlaylists", 0}, {"stageMessages", 0}, {"props", 0}, {"macros", 0}, {"stageTimers", 0},
                              {"slideLabels", 0}, {"songUsage", 0}}));
    }

    void aSingleExportsFolderIsNamedForItsItem()
    {
        TestLibrary lib;
        QTemporaryDir out;
        const QString stamp = kNow.toLocalTime().toString("yyyy-MM-dd HHmmss");
        const auto folderOf = [&](const ExportItem &item) { return QFileInfo(lib.exportOnly(item, out.path()).folder).fileName(); };

        QCOMPARE(folderOf(exportItem(lib.addService("Sunday", QDate(2026, 12, 20)))), "Visualis Service 2026-12-20 Sunday " + stamp);
        QCOMPARE(folderOf(exportItem(lib.addService("No date", {}))), "Visualis Service No date " + stamp);
        QCOMPARE(folderOf(exportItem(lib.addSong("Holy / Holy"))), "Visualis Song Holy - Holy " + stamp);
        QCOMPARE(folderOf(exportItem(lib.addPresentation("Hope 🎄", {"slide"}))), QStringLiteral("Visualis Presentation Hope 🎄 ") + stamp);
        QCOMPARE(folderOf(exportItem(lib.addTemplate("Lyrics"))), "Visualis Template Lyrics " + stamp);
    }

    void exportingADeletedItemFailsAndLeavesNothing()
    {
        TestLibrary lib;
        const Presentation deck = lib.addPresentation("Sermon", {"slide"});
        QVERIFY(PresentationStore(*lib.library).remove({deck.id}).ok);
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportOnly(exportItem(deck), out.path());

        QCOMPARE(result.error, QStringLiteral("the presentation \"Sermon\" is no longer in the library, or can't be read"));
        QCOMPARE(filesIn(out.path()), QStringList());
        QCOMPARE(QDir(out.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList());
    }

    void whatAnItemNeedsThatIsGoneIsReportedAndTheRestExported()
    {
        TestLibrary lib;
        const MediaAsset lost = lib.addMedia("lost", "png", "Lost.png");
        Song song = lib.addSong("Amazing Grace");
        song.defaultTemplate = QUuid::createUuid();
        song.defaultBackground = BackgroundRef::media(lost.id);
        lib.save(song);
        QVERIFY(QFile::remove(lib.library->mediaPath() + u'/' + lost.file));
        QTemporaryDir out;

        const LibraryExportResult result = lib.exportOnly(exportItem(song), out.path());

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.songs, 1);
        QCOMPARE(result.problems, (QStringList{"Song \"Amazing Grace\": its template is no longer in the library",
                                               "Media \"Lost.png\": its file is missing from the media folder"}));
    }
};

QTEST_GUILESS_MAIN(LibraryExportTest)
#include "tst_libraryexport.moc"
