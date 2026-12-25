#include "library/libraryexport.h"
#include "library/library.h"
#include "library/libraryfiles.h"
#include "live/savedliststore.h"
#include "live/slidelabel.h"
#include "live/songusagestore.h"
#include "live/macro.h"
#include "live/prop.h"
#include "live/stagemessage.h"
#include "live/stagetimer.h"
#include "media/mediafiles.h"
#include "media/mediajson.h"
#include "media/mediaplaylist.h"
#include "media/mediastore.h"
#include "presentation/presentationjson.h"
#include "presentation/presentationstore.h"
#include "service/servicejson.h"
#include "service/servicestore.h"
#include "song/songjson.h"
#include "song/songstore.h"
#include "template/templatejson.h"
#include "template/templatestore.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>

#include <algorithm>

#include <functional>
#include <optional>

namespace visualis {

namespace {

using namespace exportfiles;

// Writes a list, such as the stage messages, to `path`. The entries that couldn't be read go after the
// others, as stored, so a newer version can still import them. Writes no file when the list is empty.
// Sets `count` to the number of entries that could be read. Returns false when it couldn't write the
// file.
template <typename T>
bool writeList(const JsonListKind<T> &kind, const SavedList<T> &list, const QString &path, int &count,
               QStringList &problems)
{
    if (!list.error.isEmpty())
        problems << list.error;
    problems << list.warnings;
    if (!list.skipped.isEmpty())
        problems << QStringLiteral("The skipped %1 are in the export as stored, for a newer version to import.").arg(kind.many);
    count = int(list.items.size());
    return (list.items.isEmpty() && list.skipped.isEmpty())
           || writeSynced(path, savedListToJson(kind, list.items, list.skipped).toUtf8());
}

// Does the same as writeList, for a list that the library saves as a setting.
template <typename T>
bool writeSavedList(const Library &library, const SavedListKind<T> &kind, const QString &path, int &count,
                    QStringList &problems)
{
    return writeList(kind, loadSavedList(library, kind), path, count, problems);
}

// Loads each item that `summaries` lists and writes it into `folder` through FolderWriter. Returns
// how many were written. Each item that wasn't written goes into `problems` as
// "<kind> "<title>": <why>". `written` is called with each item written. Stops before the next item once `stop` is set.
template <typename Summary, typename Item>
int writeAll(const QList<Summary> &summaries, const QString &folder, const QString &suffix, const QString &kind,
             const std::function<QString(const Summary &)> &title,
             const std::function<std::optional<Item>(const Summary &)> &load,
             const std::function<QByteArray(const Item &)> &toJson, QStringList &problems,
             const std::atomic_bool *stop, const std::function<void(const Item &)> &written = {})
{
    FolderWriter writer(folder, suffix);
    int count = 0;
    for (const Summary &summary : summaries) {
        if (stop && *stop)
            break;
        const std::optional<Item> item = load(summary);
        const QString error = item ? writer.write(title(summary), toJson(*item)).error
                                   : QStringLiteral("couldn't be read from the library");
        if (!error.isEmpty()) {
            problems << QStringLiteral("%1 \"%2\": %3").arg(kind, title(summary), error);
            continue;
        }
        ++count;
        if (written)
            written(*item);
    }
    return count;
}

// Writes the library's own lists. Returns why it couldn't write one, or an empty string.
QString writeLibraryLists(Library &library, const QDir &out, LibraryExportResult &result)
{
    if (!writeSavedList(library, savedStageMessages(), out.filePath(kStageMessages), result.stageMessages, result.problems))
        return QStringLiteral("couldn't write the stage messages");
    if (!writeSavedList(library, savedProps(), out.filePath(kProps), result.props, result.problems))
        return QStringLiteral("couldn't write the props");
    if (!writeSavedList(library, savedMacros(), out.filePath(kMacros), result.macros, result.problems))
        return QStringLiteral("couldn't write the macros");
    if (!writeSavedList(library, savedStageTimers(), out.filePath(kStageTimers), result.stageTimers, result.problems))
        return QStringLiteral("couldn't write the stage timers");
    if (!writeSavedList(library, savedSlideLabels(), out.filePath(kSlideLabels), result.slideLabels, result.problems))
        return QStringLiteral("couldn't write the slide labels");
    if (!writeList(exportedSongUsage(), recordedSongUsage(library), out.filePath(kSongUsage), result.songUsage,
                   result.problems))
        return QStringLiteral("couldn't write the song usage entries");
    // A playlist can still list a file that was deleted from the library (mediaplaylist.h).
    SavedList<MediaPlaylist> playlists = loadSavedList(library, savedMediaPlaylists());
    const std::optional<QSet<QUuid>> known = MediaStore(library).ids();
    for (MediaPlaylist &playlist : playlists.items)
        playlist.keepOnly(known);
    if (!writeList(savedMediaPlaylists(), playlists, out.filePath(kMediaPlaylists), result.mediaPlaylists, result.problems))
        return QStringLiteral("couldn't write the media playlists");
    return {};
}

// The entries of `all` whose ids are in the `ids` set of `result.needs`. Without needs, every entry. A
// store's list leaves out what it can't read, so ids that `all` lacks go into the problems. `what` is the
// word for one entry.
template <typename Entry>
QList<Entry> needed(QList<Entry> all, LibraryExportResult &result, const QSet<QUuid> ItemNeeds::*ids, const QString &what)
{
    if (!result.needs)
        return all;
    const QSet<QUuid> &wanted = (*result.needs).*ids;
    all.removeIf([&](const Entry &entry) { return !wanted.contains(entry.id); });
    if (const qsizetype missing = wanted.size() - all.size(); missing > 0)
        result.problems << QStringLiteral("%1 %2 couldn't be read from the library")
                               .arg(missing).arg(missing == 1 ? what : what + u's');
    return all;
}

} // namespace

LibraryExportResult exportLibrary(const QString &databasePath, const QString &mediaFolder,
                                  const QString &parentFolder, const QDateTime &now, const std::atomic_bool *stop,
                                  const std::optional<ExportItem> &only)
{
    LibraryExportResult result;
    // Never create the chosen folder. If its drive is unplugged, creating the path would put the
    // export on the Mac's own disk.
    const QString notThere = QStringLiteral("the folder %1 isn't there. If it's on a drive, plug the drive in.")
                                 .arg(QDir::toNativeSeparators(parentFolder));
    if (!QFileInfo(parentFolder).isDir()) {
        result.error = notThere;
        return result;
    }
    auto fail = [&](const QString &error) {
        result.error = error;
        return result;
    };
    auto stopped = [&] { return stop && *stop; };
    auto cancel = [&] {
        result.cancelled = true;
        return result;
    };
    if (stopped())
        return cancel();

    // The export reads a snapshot, so it sees one moment of the library while the operator keeps
    // editing. The snapshot isn't part of the export. It is taken before the export's folder is created,
    // because the folder for a single item is named for that item.
    QTemporaryDir snapshotFolder;
    if (!snapshotFolder.isValid())
        return fail(QStringLiteral("couldn't make a folder for a copy of the library: %1").arg(snapshotFolder.errorString()));
    const DatabaseCopy copy = copyDatabase(databasePath, Library::databasePath(snapshotFolder.path()), Durable::No);
    if (!copy.error.isEmpty())
        return fail(copy.error);
    Library::OpenResult opened = Library::open(snapshotFolder.path());
    if (!opened.library)
        return fail(QStringLiteral("couldn't read the copy of the library: %1").arg(opened.message));
    Library &library = *opened.library;
    if (stopped())
        return cancel();

    const std::optional<ItemNeeds> &needs = result.needs;   // empty: export everything
    if (only) {
        result.needs = itemNeeds(library, *only);
        if (!needs->error.isEmpty())
            return fail(needs->error);
        result.problems = needs->problems;
    }
    // Whether the export is for one item and that item wasn't written. `written` is how many of its kind
    // were written. If this is true, the last problem says why.
    auto itemMissing = [&](ExportItem::Kind kind, int written) {
        return only && only->kind == kind && written == 0;
    };
    StagedFolder staged(parentFolder, (needs ? needs->folderName : QStringLiteral("Visualis Library")) + u' '
                                          + now.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HHmmss")));
    if (!staged.error().isEmpty())
        return fail(QFileInfo(parentFolder).isDir() ? staged.error() : notThere);   // it can go away during the copy
    const QDir out(staged.path());

    SongStore songs(library);
    const SongExportReport songReport =
        exportSongs(songs, needed(songs.list(), result, &ItemNeeds::songs, QStringLiteral("song")), out.filePath(kSongs), stop);
    if (songReport.cancelled)
        return cancel();
    result.songs = int(songReport.written.size());
    for (const auto &[title, error] : songReport.failed)
        result.problems << QStringLiteral("Song \"%1\": %2").arg(title, error);
    if (itemMissing(ExportItem::Kind::Song, result.songs))
        return fail(result.problems.last());

    const ServiceStore services(library);
    result.services = writeAll<ServiceSummary, Service>(
        needed(services.list(), result, &ItemNeeds::services, QStringLiteral("service")), out.filePath(kServices), kServiceSuffix,
        QStringLiteral("Service"),
        [](const ServiceSummary &s) { return serviceFileTitle(s.date, s.title); },
        [&](const ServiceSummary &s) { return services.load(s.id); }, serviceToJson, result.problems, stop);
    if (stopped())
        return cancel();
    if (itemMissing(ExportItem::Kind::Service, result.services))
        return fail(result.problems.last());

    const TemplateStore templates(library);
    QList<TemplateSummary> own = needed(templates.list(), result, &ItemNeeds::templates, QStringLiteral("template"));
    own.removeIf([](const TemplateSummary &t) { return t.builtIn; });
    result.templates = writeAll<TemplateSummary, Template>(
        own, out.filePath(kTemplates), kTemplateSuffix,
        QStringLiteral("Template"), [](const TemplateSummary &t) { return t.name; },
        [&](const TemplateSummary &t) { return templates.load(t.id); }, templateToJson, result.problems, stop);
    if (stopped())
        return cancel();
    if (itemMissing(ExportItem::Kind::Template, result.templates))
        return fail(result.problems.last());

    // The lists belong to the library, not to an item in it.
    if (!needs) {
        if (const QString error = writeLibraryLists(library, out, result); !error.isEmpty())
            return fail(error);
    }

    // The media files to copy, each listed once, with the items that use them, for the report.
    QList<MediaFile> media;
    QHash<QString, QString> owner;
    qint64 bytes = 0;
    auto needFile = [&](const QString &file, const QString &whose) {
        if (owner.contains(file))
            return;
        const QFileInfo info(QDir(mediaFolder).filePath(file));
        if (file.isEmpty() || !info.isFile()) {
            result.problems << QStringLiteral("%1: its file is missing from the media folder").arg(whose);
            return;
        }
        owner.insert(file, whose);
        media << MediaFile{file, info.size()};
        bytes += info.size();
    };

    const PresentationStore presentations(library);
    result.presentations = writeAll<PresentationStore::Summary, Presentation>(
        needed(presentations.list(), result, &ItemNeeds::presentations, QStringLiteral("presentation")),
        out.filePath(kPresentations), kPresentationSuffix,
        QStringLiteral("Presentation"),
        [](const PresentationStore::Summary &p) { return p.title; },
        [&](const PresentationStore::Summary &p) {
            std::optional<Presentation> presentation = presentations.load(p.id);
            // A single item can go to another church. The deck's path names this Mac's account and folders,
            // and the deck isn't there on another Mac.
            if (presentation && needs) {
                presentation->sourcePath.clear();
                presentation->sourceStamp = {};
            }
            return presentation;
        },
        presentationToJson, result.problems, stop, [&](const Presentation &p) {
            for (int i = 0; i < p.slides.size(); ++i)
                needFile(p.slides[i].file, QStringLiteral("Presentation \"%1\", slide %2").arg(p.title).arg(i + 1));
        });
    if (stopped())
        return cancel();
    if (itemMissing(ExportItem::Kind::Presentation, result.presentations))
        return fail(result.problems.last());

    const QList<MediaAsset> assets =
        needed(MediaStore(library).list(), result, &ItemNeeds::media, QStringLiteral("media file"));
    for (const MediaAsset &asset : assets)
        needFile(asset.file, QStringLiteral("Media \"%1\"").arg(asset.originalName));
    if (!writeSynced(out.filePath(kMediaList), mediaAssetsToJson(assets)))
        return fail(QStringLiteral("couldn't write the list of media"));
    if (stopped())
        return cancel();

    if (const QString full = roomError(bytes, parentFolder); !full.isEmpty())
        return fail(full);
    const QString mediaOut = out.filePath(kMediaFolder);
    // A file the library can't give (missing, unreadable, damaged) is reported and the export
    // goes on. An error writing the copy, such as a full or read-only destination, would fail
    // every file after it, so the export stops rather than publish a folder without its media.
    QSet<QString> notCopied;
    const MediaCopy copied = copyMedia(media, mediaFolder, mediaOut, true, stop,
                                       [&](const MediaFile &m, const QString &error, bool sourceFailed) {
                                           if (!sourceFailed) {
                                               result.error = QStringLiteral("couldn't copy %1 into the export: %2")
                                                                  .arg(owner.value(m.file), error);
                                               return false;
                                           }
                                           result.problems << QStringLiteral("%1: %2").arg(owner.value(m.file), error);
                                           notCopied.insert(m.file);
                                           return true;
                                       });
    if (copied.cancelled)
        return cancel();
    if (!result.error.isEmpty())
        return result;
    // The report counts the assets exported with their files; the manifest, what media.json lists.
    result.media = int(std::count_if(assets.begin(), assets.end(), [&](const MediaAsset &a) {
        return owner.contains(a.file) && !notCopied.contains(a.file);
    }));
    // copyMedia creates its folder again if the drive went away. The files written before it are then gone.
    if (!QFileInfo::exists(out.filePath(kMediaList)))
        return fail(notThere);
    if (const QString staging = partialFolder(mediaOut, false); !staging.isEmpty())
        QDir().rmdir(staging);   // where copyMedia staged each file; empty now

    const QJsonObject manifest{
        {"format", kFormat},
        {"version", kVersion},
        {"created", now.toUTC().toString(Qt::ISODateWithMs)},
        {"schemaVersion", copy.schemaVersion},
        {"counts", QJsonObject{{"songs", result.songs},
                               {"services", result.services},
                               {"templates", result.templates},
                               {"presentations", result.presentations},
                               {"media", int(assets.size())},
                               {"mediaPlaylists", result.mediaPlaylists},
                               {"stageMessages", result.stageMessages},
                               {"props", result.props},
                               {"macros", result.macros},
                               {"stageTimers", result.stageTimers},
                               {"slideLabels", result.slideLabels},
                               {"songUsage", result.songUsage}}},
    };
    if (!writeSynced(out.filePath(kManifest), QJsonDocument(manifest).toJson()))
        return fail(QStringLiteral("couldn't write the export's summary file"));
    result.folder = staged.publish();
    if (result.folder.isEmpty())
        return fail(QStringLiteral("couldn't finish the export in %1").arg(QDir::toNativeSeparators(parentFolder)));
    return result;
}

} // namespace visualis
