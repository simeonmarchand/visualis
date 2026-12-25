#include "library/libraryimport.h"
#include "library/libraryexport.h"
#include "library/library.h"
#include "otherprogram.h"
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
#include "scripture/itempassage.h"
#include "service/servicestore.h"
#include "song/songstore.h"
#include "template/overrides.h"
#include "template/templatestore.h"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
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
            p.slides << PresentationSlide{hash, file, QSize(1280, 720), QStringLiteral("notes")};
        }
        Library::Transaction tx(*library);
        PresentationStore(*library).write(p);
        tx.commit();
        return p;
    }
    // A service showing `song`, then `media`, with `background` as its default background and
    // as the media item's background.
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

// A use of `song`, `minutes` after 9:00 on December 20, 2026.
SongUsage usage(const Song &song, const QUuid &service = {}, int minutes = 0)
{
    const QDateTime at = QDateTime(QDate(2026, 12, 20), QTime(9, 0), QTimeZone::UTC).addSecs(60 * minutes);
    return {QUuid::createUuid(), at, at, at.date(), {},
            {.id = song.id, .service = service, .title = song.title, .authors = "Isaac Watts", .ccliNumber = "24016"}};
}

// Returns the library's song usage entries as JSON, oldest first, for comparisons.
QString recorded(const TestLibrary &lib)
{
    return savedListToJson(exportedSongUsage(), recordedSongUsage(*lib.library).items);
}
QString asJson(const QList<SongUsage> &entries) { return savedListToJson(exportedSongUsage(), entries); }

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
        QCOMPARE(media.load(snow.id)->scaling, MediaAsset::Scaling::Fit);
        QCOMPARE(media.load(art.id)->originalName, QStringLiteral("Art.jpg"));
        QCOMPARE(media.load(art.id)->stillMs, 10'000);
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

    // The stage messages (#373) that the library lacks go after its own, which don't change.
    void stageMessagesTheLibraryLacksAreAdded()
    {
        const StageMessage wrapUp{QUuid::createUuid(), "Wrap up", 0}, slower{QUuid::createUuid(), "Slower", 30};
        TestLibrary from;
        QVERIFY(from.library->setSetting(kStageMessagesSetting, savedListToJson(savedStageMessages(), {wrapUp, slower})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());

        StageMessage edited = wrapUp;
        edited.text = "Wrap it up";
        const StageMessage own{QUuid::createUuid(), "Louder", 0};
        TestLibrary to;
        QVERIFY(to.library->setSetting(kStageMessagesSetting, savedListToJson(savedStageMessages(), {own, edited})).ok());
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problems.join('\n')));
        QCOMPARE(r.imported.stageMessages, 1);
        QCOMPARE(r.alreadyThere.stageMessages, 1);
        QCOMPARE(savedListFromJson(savedStageMessages(), to.library->setting(kStageMessagesSetting)).items,
                 (StageMessageList{own, edited, slower}));

        TestLibrary empty;
        QCOMPARE(importLibrary(folder, *empty.library).imported.stageMessages, 2);
        QCOMPARE(savedListFromJson(savedStageMessages(), empty.library->setting(kStageMessagesSetting)).items,
                 (StageMessageList{wrapUp, slower}));
    }

    void stageMessagesAreNotAddedToAListThatCantBeRead()
    {
        TestLibrary from;
        QVERIFY(from.library->setSetting(kStageMessagesSetting,
                                         savedListToJson(savedStageMessages(), {{QUuid::createUuid(), "Wrap up", 0}})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        TestLibrary to;
        QVERIFY(to.library->setSetting(kStageMessagesSetting, "damaged").ok());
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QCOMPARE(r.imported.stageMessages, 0);
        QCOMPARE(r.problems.size(), 1);
        QCOMPARE(to.library->setting(kStageMessagesSetting), "damaged");
    }

    // A dropped clear time isn't a lost message, so it mustn't hide a message that is missing.
    void aMissingStageMessageIsReportedBesideABadTime()
    {
        TestLibrary from;
        QVERIFY(from.library->setSetting(kStageMessagesSetting,
                                         savedListToJson(savedStageMessages(), {{QUuid::createUuid(), "Wrap up", 0},
                                                              {QUuid::createUuid(), "Slower", 0}})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        writeFile(folder + "/stage-messages.json",
                  "[{\"id\":\"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10\",\"text\":\"Wrap up\",\"clearAfter\":-1}]");
        TestLibrary to;
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QCOMPARE(r.imported.stageMessages, 1);
        QVERIFY2(r.problems.join('\n').contains("lists 2 stage messages"), qPrintable(r.problems.join('\n')));
    }

    void badStageMessagesInAnExportAreReported()
    {
        TestLibrary from;
        QVERIFY(from.library->setSetting(kStageMessagesSetting,
                                         savedListToJson(savedStageMessages(), {{QUuid::createUuid(), "Wrap up", 0}})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        const QString file = folder + "/stage-messages.json";
        const auto problemsAfterImport = [&folder] {
            TestLibrary to;
            const LibraryImportResult r = importLibrary(folder, *to.library);
            return r.imported.stageMessages == 0 ? r.problems : QStringList();
        };
        writeFile(file, "[{\"text\":\"No id\"}]");
        QCOMPARE(problemsAfterImport().size(), 1);
        writeFile(file, "not json");
        QCOMPARE(problemsAfterImport().size(), 1);
        QVERIFY(QFile::remove(file));   // the manifest still lists one
        QCOMPARE(problemsAfterImport().size(), 1);
    }

    // Stage timers (#372) import as the messages do. An export from before stage timers has neither the
    // file nor the count.
    void stageTimersTheLibraryLacksAreAdded()
    {
        const SavedListKind<StageTimer> &kind = savedStageTimers();
        const StageTimer sermon{QUuid::createUuid(), "Sermon", StageTimer::Kind::Countdown, 1800, {}, {}};
        const StageTimer worship{QUuid::createUuid(), "Worship", StageTimer::Kind::CountUp, 300, {}, {}};
        TestLibrary from;
        QTemporaryDir before;
        const QString older = from.exportTo(before.path());
        QVERIFY(from.library->setSetting(kind.setting, savedListToJson(kind, {sermon, worship})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());

        StageTimer edited = sermon;
        edited.seconds = 2400;
        TestLibrary to;
        QVERIFY(to.library->setSetting(kind.setting, savedListToJson(kind, {edited})).ok());
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QVERIFY2(r.ok() && r.problems.isEmpty(), qPrintable(r.error + r.problems.join('\n')));
        QCOMPARE(r.imported.stageTimers, 1);
        QCOMPARE(r.alreadyThere.stageTimers, 1);
        QCOMPARE(savedListFromJson(kind, to.library->setting(kind.setting)).items, (QList<StageTimer>{edited, worship}));

        const LibraryImportResult none = importLibrary(older, *to.library);
        QVERIFY2(none.ok() && none.problems.isEmpty(), qPrintable(none.error + none.problems.join('\n')));
        QCOMPARE(none.imported.stageTimers, 0);
    }

    // Slide labels (#405) import by id. The library's own version of a label stays.
    void slideLabelsTheLibraryLacksAreAdded()
    {
        const SavedListKind<SlideLabel> &kind = savedSlideLabels();
        QList<SlideLabel> list = builtInSlideLabels();
        list[1].color = "#112233";
        list << SlideLabel{QUuid::createUuid(), "Solo", "#445566", {}};
        TestLibrary from;
        QVERIFY(from.library->setSetting(kind.setting, savedListToJson(kind, list)).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());

        SlideLabel own = list[1];
        own.name = "Band only";
        TestLibrary to;
        QVERIFY(to.library->setSetting(kind.setting, savedListToJson(kind, {own})).ok());
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QVERIFY2(r.ok() && r.problems.isEmpty(), qPrintable(r.error + r.problems.join('\n')));
        QCOMPARE(r.imported.slideLabels, 4);
        QCOMPARE(r.alreadyThere.slideLabels, 1);
        QCOMPARE(loadSavedList(*to.library, kind).items, (QList<SlideLabel>{own, list[0], list[2], list[3], list[4]}));

        // A library that never saved a list gets the export's versions of the built-in labels.
        TestLibrary fresh;
        const LibraryImportResult moved = importLibrary(folder, *fresh.library);
        QCOMPARE(moved.imported.slideLabels, 2);
        QCOMPARE(moved.alreadyThere.slideLabels, 0);
        QCOMPARE(loadSavedList(*fresh.library, kind).items, list);
        QCOMPARE(importLibrary(folder, *fresh.library).imported.slideLabels, 0);
    }

    // Props (#376) import by id. The import finds a picture that the library already has under another id.
    void propsTheLibraryLacksAreAdded()
    {
        TestLibrary from;
        const MediaAsset art = from.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art.jpg"));
        const Prop logo{.id = QUuid::createUuid(), .name = "Logo", .kind = PropKind::Picture, .media = art.id};
        const Prop giving{.id = QUuid::createUuid(), .name = "Giving", .text = "Text GIVE"};
        QVERIFY(from.library->setSetting(kPropsSetting, savedListToJson(savedProps(), {logo, giving})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());

        TestLibrary to;
        const MediaAsset mine = to.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art (mine).jpg"));
        Prop own = giving;
        own.text = "Give online";
        QVERIFY(to.library->setSetting(kPropsSetting, savedListToJson(savedProps(), {own})).ok());
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QVERIFY2(r.ok() && r.problems.isEmpty(), qPrintable(r.error + r.problems.join('\n')));
        QCOMPARE(r.imported.props, 1);
        QCOMPARE(r.alreadyThere.props, 1);
        Prop mapped = logo;
        mapped.media = mine.id;
        QCOMPARE(loadSavedList(*to.library, savedProps()).items, (PropList{own, mapped}));
    }

    // Macros (#428) import by id. A background step changes to the id that its file has in this library.
    void macrosTheLibraryLacksAreAdded()
    {
        TestLibrary from;
        const MediaAsset art = from.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art.jpg"));
        const QString prop = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const Macro sermon{.id = QUuid::createUuid(), .name = "Sermon",
                           .steps = {{"set_background", art.id.toString(QUuid::WithoutBraces)}, {"set_background", "#112233"},
                                     {"show_prop", prop}}};
        const Macro walkIn{.id = QUuid::createUuid(), .name = "Walk In", .steps = {{"clear_all"}}};
        QVERIFY(from.library->setSetting(kMacrosSetting, savedListToJson(savedMacros(), {sermon, walkIn})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());

        TestLibrary to;
        const MediaAsset mine = to.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art (mine).jpg"));
        Macro own = walkIn;
        own.name = "Before Church";
        QVERIFY(to.library->setSetting(kMacrosSetting, savedListToJson(savedMacros(), {own})).ok());
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QVERIFY2(r.ok() && r.problems.isEmpty(), qPrintable(r.error + r.problems.join('\n')));
        QCOMPARE(r.imported.macros, 1);
        QCOMPARE(r.alreadyThere.macros, 1);
        Macro mapped = sermon;
        mapped.steps[0].argument = mine.id.toString(QUuid::WithoutBraces);
        QCOMPARE(loadSavedList(*to.library, savedMacros()).items, (MacroList{own, mapped}));
    }

    // Media playlists (#419) import by id. If the library already has a playlist, it keeps its own version.
    void mediaPlaylistsTheLibraryLacksAreAdded()
    {
        const SavedListKind<MediaPlaylist> &kind = savedMediaPlaylists();
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        const MediaAsset art = from.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art.jpg"));
        const MediaPlaylist loops{QUuid::createUuid(), "Loops", {snow.id, art.id}, {{"color", "#112233"}}};
        const MediaPlaylist christmas{QUuid::createUuid(), "Christmas", {snow.id}, {}};
        QVERIFY(from.library->setSetting(kind.setting, savedListToJson(kind, {loops, christmas})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());

        TestLibrary to;
        const MediaPlaylist own{christmas.id, "Advent", {}, {}};
        QVERIFY(to.library->setSetting(kind.setting, savedListToJson(kind, {own})).ok());
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QVERIFY2(r.ok() && r.problems.isEmpty(), qPrintable(r.error + r.problems.join('\n')));
        QCOMPARE(r.imported.mediaPlaylists, 1);
        QCOMPARE(r.alreadyThere.mediaPlaylists, 1);
        QCOMPARE(loadSavedList(*to.library, kind).items, (QList<MediaPlaylist>{own, loops}));
        QCOMPARE(importLibrary(folder, *to.library).imported.mediaPlaylists, 0);

        QVERIFY(QFile::remove(folder + "/media-playlists.json"));   // the manifest still lists two
        TestLibrary third;
        QCOMPARE(importLibrary(folder, *third.library).problems.size(), 1);
    }

    // Both are kept, as two songs with the same title are, and the report says so.
    void aPlaylistWithANameTheLibraryHasIsAWarning()
    {
        const SavedListKind<MediaPlaylist> &kind = savedMediaPlaylists();
        TestLibrary from;
        const MediaPlaylist theirs{QUuid::createUuid(), "Announcements", {}, {}};
        const MediaPlaylist loops{QUuid::createUuid(), "Loops", {}, {}};
        QVERIFY(from.library->setSetting(kind.setting, savedListToJson(kind, {theirs, loops})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());

        TestLibrary to;
        const MediaPlaylist own{QUuid::createUuid(), "announcements", {}, {}};
        QVERIFY(to.library->setSetting(kind.setting, savedListToJson(kind, {own})).ok());
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problems.join('\n')));
        QCOMPARE(r.imported.mediaPlaylists, 2);
        QCOMPARE(r.warnings.size(), 1);
        QVERIFY2(r.warnings[0].contains("\"Announcements\"") && r.warnings[0].contains("both are kept"), qPrintable(r.warnings[0]));
        QVERIFY(importLibrary(folder, *to.library).warnings.isEmpty());   // it's there already

        // Two in the export can have the same name too.
        QVERIFY(from.library->setSetting(kind.setting, savedListToJson(kind, {theirs, own})).ok());
        QTemporaryDir second;
        TestLibrary empty;
        QCOMPARE(importLibrary(from.exportTo(second.path()), *empty.library).warnings.size(), 1);
    }

    // Adding the export's version would put it ahead of the library's own, and a newer version would then
    // skip its own as a repeat.
    void aPlaylistTheLibraryHasInANewerFormStaysAsItIs()
    {
        const SavedListKind<MediaPlaylist> &kind = savedMediaPlaylists();
        TestLibrary from;
        const MediaPlaylist loops{QUuid("6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a11"), "Loops", {}, {}};
        const MediaPlaylist other{QUuid::createUuid(), "Other", {}, {}};
        QVERIFY(from.library->setSetting(kind.setting, savedListToJson(kind, {loops, other})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());

        TestLibrary to;
        const QString newer = R"([{"id":"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a11","media":{"files":[]},"name":"Newer"}])";
        QVERIFY(to.library->setSetting(kind.setting, newer).ok());
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QCOMPARE(r.imported.mediaPlaylists, 1);
        QCOMPARE(r.problems.size(), 1);
        QVERIFY2(r.problems[0].contains("\"Loops\""), qPrintable(r.problems[0]));
        const SavedList<MediaPlaylist> saved = loadSavedList(*to.library, kind);
        QCOMPARE(saved.items, QList<MediaPlaylist>{other});
        QCOMPARE(saved.skipped, QJsonDocument::fromJson(newer.toUtf8()).array());
    }

    // The library can have an exported file under a different id. The playlist then lists the library's id.
    void anImportedPlaylistListsTheLibrarysOwnFiles()
    {
        const SavedListKind<MediaPlaylist> &kind = savedMediaPlaylists();
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        const MediaAsset art = from.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art.jpg"));
        const MediaPlaylist loops{QUuid::createUuid(), "Loops", {art.id, snow.id}, {}};
        QVERIFY(from.library->setSetting(kind.setting, savedListToJson(kind, {loops})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());

        TestLibrary to;
        const MediaAsset mine = to.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow (mine).mp4"));
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QVERIFY2(r.problems.isEmpty(), qPrintable(r.problems.join('\n')));
        QCOMPARE(loadSavedList(*to.library, kind).items.value(0).media, (QList<QUuid>{art.id, mine.id}));
    }

    void filesThatWerentImportedAreLeftOutOfTheirPlaylists()
    {
        const SavedListKind<MediaPlaylist> &kind = savedMediaPlaylists();
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        const MediaAsset art = from.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art.jpg"));
        const MediaPlaylist loops{QUuid::createUuid(), "Loops", {snow.id, art.id}, {}};
        const MediaPlaylist stills{QUuid::createUuid(), "Stills", {art.id}, {}};
        QVERIFY(from.library->setSetting(kind.setting, savedListToJson(kind, {loops, stills})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        QVERIFY(QFile::remove(folder + "/media/" + snow.file));

        TestLibrary to;
        const LibraryImportResult r = importLibrary(folder, *to.library);
        QCOMPARE(r.imported.mediaPlaylists, 2);
        const QStringList lines = r.problems.filter("Media playlist \"Loops\"");
        QCOMPARE(lines.size(), 1);
        QVERIFY(r.problems.filter("Stills").isEmpty());
        const QList<MediaPlaylist> saved = loadSavedList(*to.library, kind).items;
        QCOMPARE(saved.value(0).media, QList<QUuid>{art.id});
        QCOMPARE(saved.value(1).media, QList<QUuid>{art.id});
    }

    void badSlideLabelsInAnExportAreReported()
    {
        TestLibrary from;
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        const QString file = folder + "/slide-labels.json";
        const auto import = [&folder](int *imported) {
            TestLibrary to;
            const LibraryImportResult r = importLibrary(folder, *to.library);
            *imported = r.imported.slideLabels;
            return r.problems;
        };
        int imported = 0;
        // One of the four labels is usable, without its color.
        writeFile(file, "[{\"id\":\"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10\",\"name\":\"A\",\"color\":\"red\"},"
                        "{\"name\":\"B\"}, 7, {\"id\":\"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a11\",\"name\":\" \"}]");
        QCOMPARE(import(&imported).size(), 4);
        QCOMPARE(imported, 1);
        writeFile(file, "not json");
        QCOMPARE(import(&imported).size(), 1);
        QCOMPARE(imported, 0);
        QVERIFY(QFile::remove(file));   // the manifest still lists four
        QCOMPARE(import(&imported).size(), 1);
    }

    void badStageTimersInAnExportAreReported()
    {
        const SavedListKind<StageTimer> &kind = savedStageTimers();
        TestLibrary from;
        QVERIFY(from.library->setSetting(kind.setting, savedListToJson(kind, {{QUuid::createUuid(), "Worship",
                                         StageTimer::Kind::CountUp, 300, {}, {}}})).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        const QString file = folder + "/stage-timers.json";
        const auto problemsAfterImport = [&folder] {
            TestLibrary to;
            const LibraryImportResult r = importLibrary(folder, *to.library);
            return r.imported.stageTimers == 0 ? r.problems : QStringList();
        };
        writeFile(file, "[{\"id\":\"6f1c2a8e-0b4f-4b0e-9a57-1d3f8c2e5a10\",\"name\":\"A\",\"kind\":\"sunset\"}]");
        QCOMPARE(problemsAfterImport().size(), 1);
        writeFile(file, "not json");
        QCOMPARE(problemsAfterImport().size(), 1);
        QVERIFY(QFile::remove(file));   // the manifest still lists one
        QCOMPARE(problemsAfterImport().size(), 1);
    }

    // An entry (#378) keeps the ids of its song and service, and so do imported songs and services.
    // The entry is imported even when its song or service is gone.
    void songUsageEntriesAreAddedOnce()
    {
        TestLibrary from;
        const Song joy = from.addSong("Joy to the World");
        const Service sunday = from.addService("Sunday", joy, {}, {});
        Song deleted;
        deleted.id = QUuid::createUuid();
        deleted.title = "Noel";
        QList<SongUsage> used{usage(joy, sunday.id), usage(joy, {}, 5), usage(deleted, QUuid::createUuid(), 10)};
        used[1].lastShownAt = used[1].shownAt.addSecs(-1800);   // the computer's clock was set back in between
        QVERIFY(addSongUsage(*from.library, used).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        TestLibrary to;

        const LibraryImportResult r = importLibrary(folder, *to.library);

        QVERIFY2(r.ok() && r.problems.isEmpty(), qPrintable(r.error + r.problems.join('\n')));
        QCOMPARE(r.imported.songUsage, 3);
        QCOMPARE(r.alreadyThere.songUsage, 0);
        QCOMPARE(recorded(to), asJson(used));
        const SongUsageList report = songUsage(*to.library, QDate(2026, 12, 20), QDate(2026, 12, 20));
        QCOMPARE(report.entries[0].serviceTitle, QString("Sunday"));

        const LibraryImportResult again = importLibrary(folder, *to.library);
        QVERIFY2(again.ok() && again.problems.isEmpty(), qPrintable(again.error + again.problems.join('\n')));
        QCOMPARE(again.imported.songUsage, 0);
        QCOMPARE(again.alreadyThere.songUsage, 3);
        QCOMPARE(recorded(to), asJson(used));
    }

    // The library's own entry for a song, service and day doesn't change, even when the export's
    // entry has earlier or later times.
    void aSongUsageEntryTheLibraryHasIsLeftAsItIs()
    {
        TestLibrary from;
        const Song joy = from.addSong("Joy to the World");
        SongUsage theirs = usage(joy);
        theirs.lastShownAt = theirs.shownAt.addSecs(3 * 3600);
        SongUsage nextDay = usage(joy);
        nextDay.shownAt = nextDay.lastShownAt = theirs.shownAt.addDays(1);
        nextDay.day = theirs.day.addDays(1);
        QVERIFY(addSongUsage(*from.library, {theirs, nextDay}).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        TestLibrary to;
        const SongUsage own = usage(joy, {}, 60);
        QVERIFY(addSongUsage(*to.library, {own}).ok());

        const LibraryImportResult r = importLibrary(folder, *to.library);

        QCOMPARE(r.imported.songUsage, 1);
        QCOMPARE(r.alreadyThere.songUsage, 1);
        QCOMPARE(recorded(to), asJson({own, nextDay}));
    }

    // The library may already have a song with the same title, or a service with the same Planning
    // Center plan. The imported one has its own id, so its uses are added separately, and only once.
    void theUsesOfASecondCopyOfASongAreItsOwn()
    {
        TestLibrary from;
        const Song theirSong = from.addSong("Silent Night");
        Service theirService;
        theirService.title = "Christmas Eve";
        theirService.pcoPlanId = "123";
        QVERIFY(ServiceStore(*from.library).save(theirService, Library::Transaction::Lock::Wait).ok);
        const SongUsage theirs = usage(theirSong, theirService.id, 5);
        QVERIFY(addSongUsage(*from.library, {theirs}).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        TestLibrary to;
        const Song ownSong = to.addSong("Silent Night");
        Service ownService;
        ownService.title = "Christmas Eve";
        ownService.pcoPlanId = "123";
        QVERIFY(ServiceStore(*to.library).save(ownService, Library::Transaction::Lock::Wait).ok);
        const SongUsage own = usage(ownSong, ownService.id);
        QVERIFY(addSongUsage(*to.library, {own}).ok());

        QCOMPARE(importLibrary(folder, *to.library).imported.songUsage, 1);
        QCOMPARE(recorded(to), asJson({own, theirs}));
        QCOMPARE(importLibrary(folder, *to.library).imported.songUsage, 0);
        QCOMPARE(recorded(to), asJson({own, theirs}));
    }

    // An export from before #565 has neither the file nor the count.
    void anExportWithoutSongUsageImportsAsBefore()
    {
        TestLibrary from;
        const Song joy = from.addSong("Joy to the World");
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        writeManifest(folder, [](QJsonObject &manifest) {
            QJsonObject counts = manifest["counts"].toObject();
            counts.remove("songUsage");
            manifest["counts"] = counts;
        });
        TestLibrary to;
        const SongUsage own = usage(joy);
        QVERIFY(addSongUsage(*to.library, {own}).ok());

        const LibraryImportResult r = importLibrary(folder, *to.library);

        QVERIFY2(r.ok() && r.problems.isEmpty(), qPrintable(r.error + r.problems.join('\n')));
        QCOMPARE(r.imported.songs, 1);
        QCOMPARE(r.imported.songUsage, 0);
        QCOMPARE(recorded(to), asJson({own}));
    }

    void damagedSongUsageEntriesAreReportedAndTheRestImported_data()
    {
        QTest::addColumn<QString>("field");
        QTest::addColumn<QJsonValue>("value");
        QTest::newRow("no id") << "id" << QJsonValue();
        QTest::newRow("no song") << "songId" << QJsonValue("");
        QTest::newRow("a service id that isn't one") << "serviceId" << QJsonValue("sunday");
        QTest::newRow("a service id that isn't text") << "serviceId" << QJsonValue(5);
        QTest::newRow("a day that isn't one") << "day" << QJsonValue("2026-02-30");
        QTest::newRow("no first time") << "shownAt" << QJsonValue();
        QTest::newRow("no last time") << "lastShownAt" << QJsonValue(5);
        QTest::newRow("a first time before year 1 in UTC") << "shownAt" << QJsonValue("0001-01-01T00:00:00+14:00");
        QTest::newRow("a last time after year 9999 in UTC") << "lastShownAt" << QJsonValue("9999-12-31T23:59:59-14:00");
        QTest::newRow("no title") << "title" << QJsonValue();
    }
    void damagedSongUsageEntriesAreReportedAndTheRestImported()
    {
        QFETCH(QString, field);
        QFETCH(QJsonValue, value);
        TestLibrary from;
        const Song joy = from.addSong("Joy to the World");
        const SongUsage good = usage(joy, {}, 5);
        QVERIFY(addSongUsage(*from.library, {usage(joy, QUuid::createUuid()), good}).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        const QString file = folder + "/song-usage.json";
        QJsonArray entries = QJsonDocument::fromJson(readAll(file)).array();
        QJsonObject damaged = entries[0].toObject();
        damaged[field] = value;
        entries[0] = damaged;
        QVERIFY(writeFile(file, QJsonDocument(entries).toJson()));
        TestLibrary to;

        const LibraryImportResult r = importLibrary(folder, *to.library);

        QVERIFY(r.ok());
        QCOMPARE(r.problems.size(), 1);
        QVERIFY2(r.problems[0].startsWith("song-usage.json: Song usage entry 1 was skipped: "), qPrintable(r.problems[0]));
        QCOMPARE(r.imported.songs, 1);
        QCOMPARE(r.imported.songUsage, 1);
        QCOMPARE(recorded(to), asJson({good}));
    }

    // A script or a damaged disk can spoil thousands of entries, so entries with the same problem share
    // one line.
    void songUsageEntriesWithTheSameProblemAreReportedTogether()
    {
        TestLibrary from;
        const Song joy = from.addSong("Joy to the World");
        QList<SongUsage> used;
        for (int i = 0; i < 6; ++i)
            used << usage(joy, QUuid::createUuid(), i);
        QVERIFY(addSongUsage(*from.library, used).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        const QString file = folder + "/song-usage.json";
        QJsonArray entries = QJsonDocument::fromJson(readAll(file)).array();
        const auto edit = [&entries](int i, const QString &field, const QJsonValue &value) {
            QJsonObject entry = entries[i].toObject();
            entry[field] = value;
            entries[i] = entry;
        };
        for (int i : {1, 3, 4})
            edit(i, "ccliNumber", 24016);
        for (int i : {2, 5})
            edit(i, "id", "");
        QVERIFY(writeFile(file, QJsonDocument(entries).toJson()));
        TestLibrary to;

        const LibraryImportResult r = importLibrary(folder, *to.library);

        QCOMPARE(r.problems,
                 (QStringList{"song-usage.json: 3 song usage entries, such as entry 2: its CCLI number can't be read.",
                              "song-usage.json: 2 song usage entries were skipped, such as entry 3: it has no id."}));
        QCOMPARE(r.imported.songUsage, 4);
    }

    // This happens when someone edits the file by hand and types the number without quotes. The use
    // still counts, but the operator has to look the number up.
    void aSongUsageEntryWithAnUnreadableNumberOrAuthorsIsImportedAndReported_data()
    {
        QTest::addColumn<QString>("field");
        QTest::addColumn<QString>("problem");
        QTest::newRow("CCLI number") << "ccliNumber" << "song-usage.json: Song usage entry 1: its CCLI number can't be read.";
        QTest::newRow("authors") << "authors" << "song-usage.json: Song usage entry 1: its authors can't be read.";
    }
    void aSongUsageEntryWithAnUnreadableNumberOrAuthorsIsImportedAndReported()
    {
        QFETCH(QString, field);
        QFETCH(QString, problem);
        TestLibrary from;
        const Song joy = from.addSong("Joy to the World");
        QVERIFY(addSongUsage(*from.library, {usage(joy)}).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        const QString file = folder + "/song-usage.json";
        QJsonArray entries = QJsonDocument::fromJson(readAll(file)).array();
        QJsonObject edited = entries[0].toObject();
        edited[field] = 24016;
        entries[0] = edited;
        QVERIFY(writeFile(file, QJsonDocument(entries).toJson()));
        TestLibrary to;

        const LibraryImportResult r = importLibrary(folder, *to.library);

        QCOMPARE(r.problems, QStringList{problem});
        QCOMPARE(r.imported.songUsage, 1);
        edited[field] = "";
        QCOMPARE(QJsonDocument::fromJson(recorded(to).toUtf8()).array(), QJsonArray{edited});
    }

    void aSongUsageFileThatCantBeReadIsReportedAndTheRestImported()
    {
        TestLibrary from;
        const Song joy = from.addSong("Joy to the World");
        QVERIFY(addSongUsage(*from.library, {usage(joy)}).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        const QString file = folder + "/song-usage.json";
        const auto problemsAfterImport = [&folder] {
            TestLibrary to;
            const LibraryImportResult r = importLibrary(folder, *to.library);
            return r.ok() && r.imported.songs == 1 && r.imported.songUsage == 0 ? r.problems : QStringList();
        };
        writeFile(file, "not json");
        QCOMPARE(problemsAfterImport().size(), 1);
        writeFile(file, "{\"version\":2}");
        QCOMPARE(problemsAfterImport().size(), 1);
        QVERIFY(QFile::remove(file));   // the manifest still lists one
        QCOMPARE(problemsAfterImport().size(), 1);
    }

    // The import writes years of entries in several steps, so the app can handle events in between.
    // When another program blocks a step, the import reports how many entries that step left out.
    // Importing again adds them.
    void manySongUsageEntriesAreWrittenInSteps()
    {
        TestLibrary from;
        const Song joy = from.addSong("Joy to the World");
        QList<SongUsage> used;
        for (int day = 0; day < 1200; ++day) {
            SongUsage u = usage(joy);
            u.shownAt = u.lastShownAt = u.shownAt.addDays(day);
            u.day = u.day.addDays(day);
            used << u;
        }
        QVERIFY(addSongUsage(*from.library, used).ok());
        QTemporaryDir out;
        const QString folder = from.exportTo(out.path());
        TestLibrary to;
        LibraryImportWriter writer(*to.library, readLibraryExport(folder, to.library->mediaPath()));
        QVERIFY(writer.writeNext());   // the song
        QVERIFY(writer.writeNext());   // the slide labels
        QVERIFY(writer.writeNext());
        const int first = writer.result().imported.songUsage;
        QVERIFY2(first > 0 && first < 1200, qPrintable(QString::number(first)));
        OtherProgram other(to.library->folder());
        QVERIFY(other.holdWriteLock());
        while (writer.writeNext()) {
        }
        other.releaseLock();

        QCOMPARE(writer.result().imported.songUsage, first);
        QCOMPARE(writer.result().problems, QStringList{QString::number(1200 - first) + " song usage entries: the library is in use by another program"});
        const LibraryImportResult again = importLibrary(folder, *to.library);
        QCOMPARE(again.imported.songUsage, 1200 - first);
        QCOMPARE(again.alreadyThere.songUsage, first);
        QCOMPARE(recorded(to), asJson(used));
    }

    void aFolderWithoutTheManifestIsRefusedAndNothingIsImported()
    {
        TestLibrary from;
        from.addSong(QStringLiteral("Silent Night"));
        from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        // An export that stopped before writing its last file, the manifest.
        QVERIFY(QFile::remove(exported + "/library.visualis-export.json"));
        TestLibrary to;

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY(result.error.contains("isn't a finished library export"));
        QCOMPARE(result.imported, LibraryImportCounts{});
        QVERIFY(SongStore(*to.library).titles()->isEmpty());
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
        QVERIFY(SongStore(*to.library).titles()->isEmpty());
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
        // Edited since the first import. A second import mustn't undo the edits.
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
        QCOMPARE(SongStore(*to.library).titles()->size(), 1);
    }

    void aMediaFileTheLibraryHasUnderAnotherIdIsReusedAndEveryReferenceFollows()
    {
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        const MediaAsset art = from.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art.jpg"));
        const BackgroundRef snowBg = BackgroundRef::media(snow.id);
        const Template tmpl = from.addTemplate(QStringLiteral("Christmas Lyrics"), snowBg);
        const Song song = from.addSong(QStringLiteral("Silent Night"), snowBg, snow.id);
        const Service service = from.addService(QStringLiteral("Christmas Eve"), song, snow, snowBg);
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        TestLibrary to;
        // The same file, imported into this library on its own.
        const MediaAsset mine = to.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow (mine).mp4"));
        const BackgroundRef mineBg = BackgroundRef::media(mine.id);

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY2(result.problems.isEmpty(), qPrintable(result.problems.join(u'\n')));
        QCOMPARE(result.mediaReused, 1);
        QCOMPARE(result.imported.media, 1);
        QVERIFY(!MediaStore(*to.library).load(snow.id));
        QCOMPARE(MediaStore(*to.library).load(art.id)->contentHash, art.contentHash);
        QCOMPARE(TemplateStore(*to.library).load(tmpl.id)->background, mineBg);
        const Song s = *SongStore(*to.library).load(song.id);
        QCOMPARE(s.defaultBackground, mineBg);
        QCOMPARE(s.artwork, mine.id);
        QCOMPARE(s.groups[0].defaultBackground, mineBg);
        QCOMPARE(overrideBackground(s.groups[0].slideOverride(0)), mineBg);
        const Service sv = *ServiceStore(*to.library).load(service.id);
        QCOMPARE(sv.defaultBackground, mineBg);
        QCOMPARE(overrideBackground(sv.items[0].overrides), mineBg);
        QCOMPARE(sv.items[1].ref, mine.id);
    }

    void aSongWithATitleTheLibraryHasUnderAnotherIdIsImportedWithAWarning()
    {
        TestLibrary from;
        const Song theirs = from.addSong(QStringLiteral("Amazing Grace"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        TestLibrary to;
        const Song mine = to.addSong(QStringLiteral("Amazing Grace"));

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QCOMPARE(result.imported.songs, 1);
        QVERIFY(SongStore(*to.library).load(theirs.id));
        QVERIFY(SongStore(*to.library).load(mine.id));
        QCOMPARE(result.warnings.size(), 1);
        QVERIFY2(result.warnings[0].contains("a different song titled \"Amazing Grace\" is already in the library"),
                 qPrintable(result.warnings[0]));
    }

    void aDamagedMediaFileIsReportedAndSkippedAndTheRestIsImported()
    {
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        const MediaAsset art = from.addMedia("album art", QStringLiteral("jpg"), QStringLiteral("Art.jpg"));
        const Song song = from.addSong(QStringLiteral("Silent Night"), BackgroundRef::media(snow.id));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        QVERIFY(writeFile(exported + "/media/" + snow.file, "not the snow video"));
        TestLibrary to;

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.problems, QStringList{"Media \"Snow.mp4\": its content doesn't match its name"});
        QCOMPARE(result.imported.media, 1);
        QVERIFY(!MediaStore(*to.library).load(snow.id));
        QVERIFY(!to.hasMediaFile(snow.file));
        QVERIFY(MediaStore(*to.library).load(art.id));
        // The song still imports and shows its background as missing, as it would on the Mac it
        // came from if the file went missing.
        QCOMPARE(SongStore(*to.library).load(song.id)->defaultBackground, BackgroundRef::media(snow.id));
    }

    void aMediaFileMissingFromTheExportIsReported()
    {
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        QVERIFY(QFile::remove(exported + "/media/" + snow.file));
        TestLibrary to;

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.problems.size(), 1);
        QVERIFY2(result.problems[0].startsWith("Media \"Snow.mp4\": "), qPrintable(result.problems[0]));
        QVERIFY(MediaStore(*to.library).list().isEmpty());
    }

    void aFileThatIsntAnItemIsReportedAndTheRestIsImported()
    {
        TestLibrary from;
        from.addSong(QStringLiteral("Silent Night"));
        const Template tmpl = from.addTemplate(QStringLiteral("Christmas Lyrics"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        QVERIFY(writeFile(exported + "/songs/Broken.visualis-song.json", "{ not json"));
        QVERIFY(writeFile(exported + "/services/Broken.visualis-service.json", "{}"));
        TestLibrary to;

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.imported.songs, 1);
        QCOMPARE(result.imported.templates, 1);
        QCOMPARE(result.problems.size(), 2);
        QVERIFY2(result.problems.filter("Song file Broken.visualis-song.json: ").size() == 1, qPrintable(result.problems.join(u'\n')));
        QVERIFY2(result.problems.filter("Service file Broken.visualis-service.json: ").size() == 1, qPrintable(result.problems.join(u'\n')));
        QVERIFY(TemplateStore(*to.library).load(tmpl.id));
    }

    void aPresentationWithAMissingSlideImageIsImportedWithAWarning()
    {
        TestLibrary from;
        const Presentation deck = from.addPresentation(QStringLiteral("Advent 3"), {"slide one", "slide two"});
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        QVERIFY(QFile::remove(exported + "/media/" + deck.slides[1].file));
        TestLibrary to;

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QCOMPARE(result.imported.presentations, 1);
        QCOMPARE(PresentationStore(*to.library).load(deck.id)->slides.size(), 2);
        QVERIFY(to.hasMediaFile(deck.slides[0].file));
        QCOMPARE(result.problems.size(), 1);
        QVERIFY2(result.problems[0].startsWith("Presentation \"Advent 3\", slide 2: "), qPrintable(result.problems[0]));
    }

    void aMediaFileRemovedBeforeItsRowIsWrittenIsReported()
    {
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        TestLibrary to;
        LibraryExportContents read = readLibraryExport(exported, to.library->mediaPath());
        QCOMPARE(read.media.size(), 1);
        // Deleting another item with the same file removes it while the import is between steps.
        QVERIFY(QFile::remove(to.library->mediaPath() + u'/' + snow.file));
        LibraryImportWriter writer(*to.library, std::move(read));

        while (writer.writeNext()) {
        }

        QVERIFY(MediaStore(*to.library).list().isEmpty());
        QCOMPARE(writer.result().problems, QStringList{"Media \"Snow.mp4\": its file is no longer in the library's media folder"});
    }

    void writesDontWaitForAnotherProgramsLockAndReportWhatWasntImported()
    {
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        const Song song = from.addSong(QStringLiteral("Silent Night"));
        from.addTemplate(QStringLiteral("Christmas Lyrics"));
        from.addPresentation(QStringLiteral("Advent 3"), {"slide one"});
        from.addService(QStringLiteral("Christmas Eve"), song, snow, {});
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        TestLibrary to;
        OtherProgram other(to.library->folder());
        QVERIFY(other.holdWriteLock());
        QElapsedTimer took;
        took.start();

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY(took.elapsed() < Library::kBusyTimeoutMs);
        QCOMPARE(result.imported, LibraryImportCounts{});
        QCOMPARE(result.problems.size(), 5);
        for (const QString &line : result.problems)
            QVERIFY2(line.contains("in use by another program"), qPrintable(line));
        other.releaseLock();
        // Nothing was overwritten, so importing again adds the rest.
        QCOMPARE(importLibrary(exported, *to.library).imported, (LibraryImportCounts{1, 1, 1, 1, 1}));
    }

    void cancellingBeforeTheWritesImportsNothing()
    {
        TestLibrary from;
        from.addSong(QStringLiteral("Silent Night"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        TestLibrary to;
        const std::atomic_bool stop = true;

        const LibraryImportResult result = importLibrary(exported, *to.library, &stop);

        QVERIFY(result.cancelled);
        QVERIFY(SongStore(*to.library).titles()->isEmpty());
    }

    void cancellingTheWritesStopsBeforeTheNextItemAndKeepsWhatWasImported()
    {
        TestLibrary from;
        from.addSong(QStringLiteral("Amazing Grace"));
        from.addSong(QStringLiteral("Silent Night"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        TestLibrary to;
        LibraryImportWriter writer(*to.library, readLibraryExport(exported, to.library->mediaPath()));
        QVERIFY(writer.writeNext());

        writer.cancel();

        QVERIFY(!writer.writeNext());
        QVERIFY(writer.result().cancelled);
        QCOMPARE(writer.result().imported.songs, 1);
        QCOMPARE(*SongStore(*to.library).titles(), QStringList{"Amazing Grace"});
    }

    // #555: the "both are kept" check counts a song the operator saves while the import is writing
    // songs.
    void aSongTheOperatorSavesMidImportCountsForTitleClashes()
    {
        TestLibrary from;
        from.addSong(QStringLiteral("Amazing Grace"));
        from.addSong(QStringLiteral("Silent Night"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        TestLibrary to;
        LibraryImportWriter writer(*to.library, readLibraryExport(exported, to.library->mediaPath()));
        QVERIFY(writer.writeNext());   // the first song
        Song operators;
        operators.title = QStringLiteral("Silent Night");
        QVERIFY(SongStore(*to.library).saveAlone(operators, Library::Transaction::Lock::NowOrBusy).ok);

        while (writer.writeNext()) {
        }

        QCOMPARE(writer.result().imported.songs, 2);
        QCOMPARE(writer.result().warnings.size(), 1);
        QVERIFY2(writer.result().warnings[0].contains("titled \"Silent Night\" is already in the library; both are kept"),
                 qPrintable(writer.result().warnings[0]));
    }

    void aMediaFileMissingFromTheExportThatTheLibraryHasIsntAProblem()
    {
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        const Presentation deck = from.addPresentation(QStringLiteral("Advent 3"), {"slide one"});
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        QVERIFY(QFile::remove(exported + "/media/" + snow.file));
        QVERIFY(QFile::remove(exported + "/media/" + deck.slides[0].file));
        TestLibrary to;
        const MediaAsset mine = to.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow (mine).mp4"));
        QVERIFY(writeFile(to.library->mediaPath() + u'/' + deck.slides[0].file, "slide one"));

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY2(result.problems.isEmpty(), qPrintable(result.problems.join(u'\n')));
        QCOMPARE(result.mediaReused, 1);
        QCOMPARE(result.imported.presentations, 1);
        QCOMPARE(readAll(to.library->mediaPath() + u'/' + mine.file), QByteArray("snow video"));
    }

    // An export that a Finder copy left incomplete has its manifest, but not every file.
    void aPartlyCopiedExportIsReported()
    {
        TestLibrary from;
        const MediaAsset snow = from.addMedia("snow video", QStringLiteral("mp4"), QStringLiteral("Snow.mp4"));
        from.addSong(QStringLiteral("Amazing Grace"), BackgroundRef::media(snow.id));
        from.addSong(QStringLiteral("Silent Night"));
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        QVERIFY(QFile::remove(exported + "/media.json"));
        QVERIFY(QFile::remove(exported + "/songs/Silent Night.visualis-song.json"));
        TestLibrary to;

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QVERIFY2(result.ok(), qPrintable(result.error));
        QCOMPARE(result.imported.songs, 1);
        QCOMPARE(result.problems,
                 (QStringList{"The export lists 1 media file, but its list of media, media.json, is missing, so no "
                              "media was imported. The export may not have been copied whole.",
                              "The export lists 2 songs, but 1 is in it. The export may not have been copied whole."}));
    }

    void aManifestWithoutANumberForItsVersionIsRefused()
    {
        TestLibrary from;
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        writeManifest(exported, [](QJsonObject &m) { m["version"] = "2"; });
        TestLibrary to;

        QVERIFY(importLibrary(exported, *to.library).error.contains("can't be read as a library export"));
        writeManifest(exported, [](QJsonObject &m) { m.remove("version"); });
        QVERIFY(importLibrary(exported, *to.library).error.contains("can't be read as a library export"));
    }

    void aServiceForAPlanTheLibraryHasIsImportedWithAWarning()
    {
        TestLibrary from;
        Service theirs;
        theirs.title = QStringLiteral("Christmas Eve");
        theirs.pcoPlanId = QStringLiteral("70001");
        QVERIFY(ServiceStore(*from.library).save(theirs, Library::Transaction::Lock::Wait).ok);
        QTemporaryDir out;
        const QString exported = from.exportTo(out.path());
        TestLibrary to;
        Service mine;
        mine.title = QStringLiteral("Christmas Eve (church)");
        mine.pcoPlanId = QStringLiteral("70001");
        QVERIFY(ServiceStore(*to.library).save(mine, Library::Transaction::Lock::Wait).ok);

        const LibraryImportResult result = importLibrary(exported, *to.library);

        QCOMPARE(result.imported.services, 1);
        QVERIFY(ServiceStore(*to.library).load(theirs.id));
        QCOMPARE(result.warnings,
                 QStringList{"Service \"Christmas Eve\": its Planning Center plan is already in the library as "
                             "\"Christmas Eve (church)\"; both are kept"});
    }

    // #430. Exports one item of each kind from a library that has more. The import adds that item unchanged
    // and nothing else. A second import finds that everything is already there.
    void aSingleExportImportsWholeAndAlone_data()
    {
        QTest::addColumn<ExportItem::Kind>("kind");
        QTest::addColumn<QStringList>("songs");
        QTest::addColumn<QStringList>("presentations");
        QTest::addColumn<QStringList>("templates");
        QTest::addColumn<QStringList>("media");
        using Kind = ExportItem::Kind;
        const QStringList ofSong{"Artwork.png", "Bridge.png", "Clouds.mp4", "Song template.png", "Verse.png"};
        QTest::newRow("service") << Kind::Service << QStringList{"Amazing Grace"} << QStringList{"Sermon"}
                                 << QStringList{"Item template", "Reference template", "Slide template", "Song template"}
                                 << QStringList{"Artwork.png", "Bridge.png", "Clip.mp4", "Clouds.mp4", "Default.png",
                                                "Item.png", "Reference.png", "Song template.png", "Verse.png"};
        QTest::newRow("song") << Kind::Song << QStringList{"Amazing Grace"} << QStringList()
                              << QStringList{"Slide template", "Song template"} << ofSong;
        QTest::newRow("presentation") << Kind::Presentation << QStringList() << QStringList{"Sermon"} << QStringList()
                                      << QStringList();
        QTest::newRow("template") << Kind::Template << QStringList() << QStringList() << QStringList{"Song template"}
                                  << QStringList{"Song template.png"};
    }
    void aSingleExportImportsWholeAndAlone()
    {
        QFETCH(ExportItem::Kind, kind);
        TestLibrary from;
        const auto picture = [&](const QString &name) {
            return BackgroundRef::media(from.addMedia(name.toUtf8(), "png", name + ".png").id);
        };
        const Template songTemplate = from.addTemplate("Song template", picture("Song template"));
        const Template slideTemplate = from.addTemplate("Slide template");
        const Template itemTemplate = from.addTemplate("Item template");
        Song song = from.addSong("Amazing Grace", BackgroundRef::media(from.addMedia("clouds", "mp4", "Clouds.mp4").id),
                                 picture("Artwork").mediaAsset());
        song.defaultTemplate = songTemplate.id;
        song.groups[0].defaultBackground = picture("Verse");
        overrides::setTemplate(song.groups[0].slideOverrides[1], slideTemplate.id);
        overrides::setBackground(song.groups[0].slideOverrides[1], picture("Bridge"));
        QVERIFY(SongStore(*from.library).saveAlone(song, Library::Transaction::Lock::Wait).ok);
        const Presentation deck = from.addPresentation("Sermon", {"slide one", "slide two"});
        Service service = from.addService("Sunday", song, from.addMedia("clip", "mp4", "Clip.mp4"), picture("Default"));
        ServiceItem deckItem;
        deckItem.kind = ServiceItem::Kind::Presentation;
        deckItem.title = deck.title;
        deckItem.ref = deck.id;
        ServiceItem reading;
        reading.kind = ServiceItem::Kind::Scripture;
        reading.title = reading.body = "John 3:16";
        overrides::setTemplate(reading.overrides, itemTemplate.id);
        overrides::setBackground(reading.overrides, picture("Item"));
        const Template referenceTemplate = from.addTemplate("Reference template", picture("Reference"));
        itempassage::setReferenceTemplate(reading.passage, referenceTemplate.id);
        service.items << deckItem << reading;
        QVERIFY(ServiceStore(*from.library).save(service, Library::Transaction::Lock::Wait).ok);
        // The export must leave these out.
        const MediaAsset other = from.addMedia("other", "png", "Other.png");
        const Song otherSong = from.addSong("Another song", BackgroundRef::media(other.id));
        from.addPresentation("Another deck", {"another slide"});
        from.addTemplate("Another template");
        from.addService("Another service", otherSong, other, {});
        const Prop logo{.id = QUuid::createUuid(), .name = "Logo", .kind = PropKind::Picture, .media = other.id};
        QVERIFY(from.library->setSetting(kPropsSetting, savedListToJson(savedProps(), {logo})).ok());
        const Macro walkIn{.id = QUuid::createUuid(), .name = "Walk In", .steps = {{"clear_all"}}};
        QVERIFY(from.library->setSetting(kMacrosSetting, savedListToJson(savedMacros(), {walkIn})).ok());

        const ExportItem item = kind == ExportItem::Kind::Service ? ExportItem{kind, service.id, service.title}
                                : kind == ExportItem::Kind::Song ? ExportItem{kind, song.id, song.title}
                                : kind == ExportItem::Kind::Presentation ? ExportItem{kind, deck.id, deck.title}
                                                                         : ExportItem{kind, songTemplate.id, songTemplate.name};
        QTemporaryDir out;
        const LibraryExportResult exported =
            exportLibrary(from.library->databasePath(), from.library->mediaPath(), out.path(), kNow, nullptr, item);
        QVERIFY2(exported.ok(), qPrintable(exported.error));
        QCOMPARE(exported.problems, QStringList());

        TestLibrary to;
        const LibraryImportResult r = importLibrary(exported.folder, *to.library);
        QVERIFY2(r.ok(), qPrintable(r.error));
        QCOMPARE(r.problems, QStringList());
        QCOMPARE(r.warnings, QStringList());

        const auto names = [](const auto &list, auto name) {
            QStringList out;
            for (const auto &entry : list)
                out << entry.*name;
            out.sort();
            return out;
        };
        QList<TemplateSummary> templates = TemplateStore(*to.library).list();
        templates.removeIf([](const TemplateSummary &t) { return t.builtIn; });
        QTEST(names(SongStore(*to.library).list(), &SongSummary::title), "songs");
        QTEST(names(PresentationStore(*to.library).list(), &PresentationStore::Summary::title), "presentations");
        QTEST(names(templates, &TemplateSummary::name), "templates");
        QTEST(names(MediaStore(*to.library).list(), &MediaAsset::originalName), "media");
        QCOMPARE(ServiceStore(*to.library).list().size(), kind == ExportItem::Kind::Service ? 1 : 0);
        QVERIFY(loadSavedList(*to.library, savedProps()).items.isEmpty());
        QVERIFY(loadSavedList(*to.library, savedMacros()).items.isEmpty());

        for (const SongSummary &s : SongStore(*to.library).list())
            QVERIFY(sameContent(*SongStore(*to.library).load(s.id), *SongStore(*from.library).load(s.id)));
        for (const TemplateSummary &t : std::as_const(templates))
            QCOMPARE(TemplateStore(*to.library).load(t.id)->background, TemplateStore(*from.library).load(t.id)->background);
        for (const ServiceSummary &s : ServiceStore(*to.library).list())
            QCOMPARE(ServiceStore(*to.library).load(s.id)->items, ServiceStore(*from.library).load(s.id)->items);
        for (const ServiceSummary &s : ServiceStore(*to.library).list())
            QCOMPARE(ServiceStore(*to.library).load(s.id)->defaultBackground, service.defaultBackground);
        for (const PresentationStore::Summary &p : PresentationStore(*to.library).list()) {
            const QList<PresentationSlide> slides = PresentationStore(*to.library).load(p.id)->slides;
            QCOMPARE(slides, deck.slides);
            for (const PresentationSlide &slide : slides)
                QVERIFY(to.hasMediaFile(slide.file));
        }
        for (const MediaAsset &asset : MediaStore(*to.library).list())
            QVERIFY(to.hasMediaFile(asset.file));

        const LibraryImportResult again = importLibrary(exported.folder, *to.library);
        QVERIFY2(again.ok(), qPrintable(again.error));
        QCOMPARE(again.problems, QStringList());
        QCOMPARE(again.imported.songs + again.imported.services + again.imported.templates + again.imported.presentations
                     + again.imported.media, 0);
        QCOMPARE(again.alreadyThere.songs, r.imported.songs);
        QCOMPARE(again.alreadyThere.services, r.imported.services);
        QCOMPARE(again.alreadyThere.templates, r.imported.templates);
        QCOMPARE(again.alreadyThere.presentations, r.imported.presentations);
        QCOMPARE(again.alreadyThere.media, r.imported.media);
    }
};

QTEST_GUILESS_MAIN(LibraryImportTest)
#include "tst_libraryimport.moc"
