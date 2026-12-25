#include "library/libraryimport.h"
#include "library/library.h"
#include "library/libraryexport.h"
#include "library/libraryfiles.h"
#include "live/savedliststore.h"
#include "live/songusagestore.h"
#include "media/mediafiles.h"
#include "media/mediajson.h"
#include "media/mediastore.h"
#include "presentation/presentationjson.h"
#include "presentation/presentationstore.h"
#include "service/servicejson.h"
#include "service/servicestore.h"
#include "song/songjson.h"
#include "song/songstore.h"
#include "template/overrides.h"
#include "template/templatejson.h"
#include "template/templatestore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QSet>

#include <algorithm>
#include <utility>

namespace visualis {

namespace {

using namespace exportfiles;

// Each file is a few KB, or a few hundred KB for a long deck's notes or a big media list. A file
// far bigger than that isn't an export file, and the import doesn't read it into memory.
constexpr qint64 kMaxItemBytes = 4 * 1024 * 1024;
constexpr qint64 kMaxMediaListBytes = 64 * 1024 * 1024;
constexpr qint64 kMaxSavedListBytes = 4 * 1024 * 1024;
constexpr qint64 kMaxSongUsageBytes = 64 * 1024 * 1024;   // decades of entries

// The number of song usage entries in each write. Writing years of entries at once would block the
// GUI thread.
constexpr qsizetype kUsagePerWrite = 500;

struct FileRead {
    QByteArray bytes;
    QString error;   // empty when read
};

FileRead readFile(const QString &path, qint64 maxBytes)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {{}, f.errorString()};
    QByteArray bytes = f.read(maxBytes + 1);   // bounded, in case it grew since it was listed
    if (bytes.size() > maxBytes)
        return {{}, QStringLiteral("it's too large")};
    return {std::move(bytes), {}};
}

QFileInfoList itemFiles(const QString &folder, const QString &suffix)
{
    return QDir(folder).entryInfoList({u'*' + suffix}, QDir::Files, QDir::Name | QDir::IgnoreCase);
}

// The result of reading one item's JSON.
template <typename Item>
struct Parsed {
    std::optional<Item> item;
    QString error;
    QStringList warnings;
};

// Reads each file in `folder` ending in `suffix` with `parse`. A file that can't be read is
// reported in `problems` as "<kind> file <name>: <why>".
template <typename Item, typename Parse>
QList<Item> readItems(const QString &folder, const QString &suffix, const QString &kind, LibraryImportResult &result,
                      Parse parse)
{
    QList<Item> items;
    for (const QFileInfo &file : itemFiles(folder, suffix)) {
        const FileRead read = readFile(file.absoluteFilePath(), kMaxItemBytes);
        Parsed<Item> parsed = read.error.isEmpty() ? parse(read.bytes) : Parsed<Item>{{}, read.error, {}};
        for (const QString &w : std::as_const(parsed.warnings))
            result.warnings << QStringLiteral("%1 file %2: %3").arg(kind, file.fileName(), w);
        if (!parsed.item) {
            result.problems << QStringLiteral("%1 file %2: %3").arg(kind, file.fileName(), parsed.error);
            continue;
        }
        items << std::move(*parsed.item);
    }
    return items;
}

// Why a transaction didn't open, for the report.
QString notOpened(const Library::Transaction &tx)
{
    return tx.busy() ? QStringLiteral("The library is in use by another program.") : tx.error();
}

struct Manifest {
    QString error;        // why `folder` isn't an export this version can import; empty when it is
    QJsonObject counts;   // how many items of each kind the export wrote
};

Manifest readManifest(const QString &folder)
{
    const QString path = QDir(folder).filePath(kManifest);
    if (!QFileInfo(path).isFile())
        return {QStringLiteral("%1 isn't a finished library export: it has no %2. Choose the folder that "
                               "Export Library made, or export the library again.")
                    .arg(QDir::toNativeSeparators(folder), kManifest),
                {}};
    const FileRead read = readFile(path, kMaxItemBytes);
    const QJsonObject manifest = QJsonDocument::fromJson(read.bytes).object();
    if (manifest.value(u"format").toString() != QLatin1String(kFormat) || !manifest.value(u"version").isDouble())
        return {QStringLiteral("%1 can't be read as a library export.").arg(kManifest), {}};
    if (manifest.value(u"version").toInt() > kVersion)
        return {QStringLiteral("This export was made by a newer version of Visualis. Update Visualis to import it."), {}};
    return {{}, manifest.value(u"counts").toObject()};
}

QString countOf(int n, const QString &one, const QString &many)
{
    return QStringLiteral("%1 %2").arg(n).arg(n == 1 ? one : many);
}

// A problem line when the export holds fewer items of a kind than its manifest lists, as when a
// copy of a finished export was cut short.
void checkCount(LibraryImportResult &r, const QJsonObject &counts, const char *key, qsizetype found, const QString &one,
                const QString &many)
{
    const int listed = counts.value(QLatin1String(key)).toInt();
    if (found >= listed)
        return;
    r.problems << QStringLiteral("The export lists %1, but %2 %3 in it. The export may not have been copied whole.")
                      .arg(countOf(listed, one, many))
                      .arg(found)
                      .arg(QLatin1String(found == 1 ? "is" : "are"));
}

// The bytes of a list's file `name` in the export. Returns nothing when the file can't be read, which
// it reports, or isn't there, which it reports if the manifest counts entries.
template <typename T>
std::optional<QByteArray> readListFile(LibraryImportResult &r, const QDir &in, const char *name,
                                       const JsonListKind<T> &kind, const QJsonObject &counts, const char *key,
                                       qint64 maxBytes)
{
    const QString path = in.filePath(QLatin1String(name));
    if (!QFileInfo(path).isFile()) {
        checkCount(r, counts, key, 0, kind.one, kind.many);
        return std::nullopt;
    }
    FileRead read = readFile(path, maxBytes);
    if (!read.error.isEmpty()) {
        r.problems << QStringLiteral("%1: %2").arg(QLatin1String(name), read.error);
        return std::nullopt;
    }
    return std::move(read.bytes);
}

// The saved list in the export's file `name`, such as the stage messages. Reports the entries that
// can't be read, and the entries that the manifest counts but the file lacks.
template <typename T>
QList<T> readSavedList(LibraryImportResult &r, const QDir &in, const char *name, const SavedListKind<T> &kind,
                       const QJsonObject &counts, const char *key)
{
    const std::optional<QByteArray> bytes = readListFile(r, in, name, kind, counts, key, kMaxSavedListBytes);
    if (!bytes)
        return {};
    const SavedList<T> list = savedListFromJson(kind, QString::fromUtf8(*bytes));
    if (!list.error.isEmpty())
        r.problems << QStringLiteral("%1: %2").arg(QLatin1String(name), list.error);
    for (const QString &w : list.warnings)
        r.problems << QStringLiteral("%1: %2").arg(QLatin1String(name), w);
    if (list.error.isEmpty())
        checkCount(r, counts, key, list.items.size() + list.skipped.size(), kind.one, kind.many);
    return list.items;
}

// The export's song usage entries. Reports what readSavedList does, but gives entries with the same
// problem one line. A file this large can hold millions of bad entries, so it counts them as it reads
// and keeps nothing else of them.
QList<SongUsage> readSongUsage(LibraryImportResult &r, const QDir &in, const QJsonObject &counts)
{
    const JsonListKind<SongUsage> &kind = exportedSongUsage();
    const std::optional<QByteArray> bytes = readListFile(r, in, kSongUsage, kind, counts, "songUsage", kMaxSongUsageBytes);
    if (!bytes)
        return {};
    struct Group {
        QString problem;
        bool skipped;
        qsizetype first;   // the index of the first entry with this problem
        int count;
    };
    QList<Group> groups;   // a few at most, one for each problem songUsageFromJson can find
    QList<SongUsage> items;
    qsizetype found = 0;
    const bool isList = visitJsonList(kind, *bytes, [&](qsizetype i, const QJsonValue &, const std::optional<SongUsage> &item,
                                                        const QString &problem) {
        ++found;
        if (item)
            items << *item;
        if (problem.isEmpty())
            return;
        const auto same = std::find_if(groups.begin(), groups.end(), [&](const Group &g) {
            return g.problem == problem && g.skipped == !item;
        });
        if (same == groups.end())
            groups << Group{problem, !item, i, 1};
        else
            ++same->count;
    });
    if (!isList) {
        r.problems << QStringLiteral("%1: The %2 couldn't be read.").arg(QLatin1String(kSongUsage), kind.many);
        return {};
    }
    for (const Group &g : std::as_const(groups)) {
        const QString line = g.count == 1 ? entryProblem(kind, g.first, g.skipped, g.problem)
                                          : QStringLiteral("%1%2, such as entry %3: %4.")
                                                .arg(countOf(g.count, kind.one, kind.many),
                                                     g.skipped ? QStringLiteral(" were skipped") : QString(),
                                                     QString::number(g.first + 1), g.problem);
        r.problems << QStringLiteral("%1: %2").arg(QLatin1String(kSongUsage), line);
    }
    checkCount(r, counts, "songUsage", found, kind.one, kind.many);
    return items;
}

} // namespace

LibraryExportContents readLibraryExport(const QString &folder, const QString &mediaFolder, const std::atomic_bool *stop,
                                        const MakeThumbnail &thumbnail)
{
    LibraryExportContents out;
    LibraryImportResult &r = out.result;
    auto stopped = [&] { return stop && *stop; };
    const Manifest manifest = readManifest(folder);
    if (r.error = manifest.error; !r.error.isEmpty())
        return out;
    const QDir in(folder);

    QList<MediaAsset> assets;
    if (const QString list = in.filePath(kMediaList); QFileInfo(list).isFile()) {
        const FileRead read = readFile(list, kMaxMediaListBytes);
        MediaJsonResult media = read.error.isEmpty() ? mediaAssetsFromJson(read.bytes) : MediaJsonResult{{}, read.error, {}};
        if (!media.error.isEmpty())
            r.problems << QStringLiteral("The list of media, %1: %2. No media was imported.").arg(kMediaList, media.error);
        assets = media.assets;
        for (const QString &w : std::as_const(media.warnings))
            r.problems << QStringLiteral("%1: %2").arg(kMediaList, w);
        if (media.error.isEmpty())
            checkCount(r, manifest.counts, "media", media.assets.size() + media.warnings.size(), "media file", "media files");
    } else if (const int listed = manifest.counts.value(u"media").toInt(); listed > 0) {
        r.problems << QStringLiteral("The export lists %1, but its list of media, %2, is missing, so no media was "
                                     "imported. The export may not have been copied whole.")
                          .arg(countOf(listed, "media file", "media files"), kMediaList);
    }
    out.templates = readItems<Template>(in.filePath(kTemplates), kTemplateSuffix, QStringLiteral("Template"), r,
                                        [](const QByteArray &bytes) {
                                            TemplateJsonResult t = templateFromJson(bytes);
                                            return Parsed<Template>{std::move(t.tmpl), t.error, t.warnings};
                                        });
    checkCount(r, manifest.counts, "templates", itemFiles(in.filePath(kTemplates), kTemplateSuffix).size(), "template",
               "templates");
    const QFileInfoList songs = songFiles(in.filePath(kSongs));
    checkCount(r, manifest.counts, "songs", songs.size(), "song", "songs");
    for (const QFileInfo &file : songs)
        out.songs << readSongFile(file);
    out.presentations = readItems<Presentation>(in.filePath(kPresentations), kPresentationSuffix,
                                                QStringLiteral("Presentation"), r, [](const QByteArray &bytes) {
                                                    PresentationJsonResult p = presentationFromJson(bytes);
                                                    return Parsed<Presentation>{std::move(p.presentation), p.error, {}};
                                                });
    checkCount(r, manifest.counts, "presentations", itemFiles(in.filePath(kPresentations), kPresentationSuffix).size(),
               "presentation", "presentations");
    checkCount(r, manifest.counts, "services", itemFiles(in.filePath(kServices), kServiceSuffix).size(), "service",
               "services");
    out.services = readItems<Service>(in.filePath(kServices), kServiceSuffix, QStringLiteral("Service"), r,
                                      [](const QByteArray &bytes) {
                                          ServiceJsonResult sv = serviceFromJson(bytes);
                                          return Parsed<Service>{std::move(sv.service), sv.error, sv.warnings};
                                      });
    if (stopped()) {
        r.cancelled = true;
        return out;
    }

    // An older export has no media playlists (#419), stage messages (#373), stage timers (#372), slide
    // labels (#405), song usage entries (#565) or macros (#428), and has no counts for them.
    out.mediaPlaylists = readSavedList(r, in, kMediaPlaylists, savedMediaPlaylists(), manifest.counts, "mediaPlaylists");
    out.stageMessages = readSavedList(r, in, kStageMessages, savedStageMessages(), manifest.counts, "stageMessages");
    out.props = readSavedList(r, in, kProps, savedProps(), manifest.counts, "props");
    out.macros = readSavedList(r, in, kMacros, savedMacros(), manifest.counts, "macros");
    out.stageTimers = readSavedList(r, in, kStageTimers, savedStageTimers(), manifest.counts, "stageTimers");
    out.slideLabels = readSavedList(r, in, kSlideLabels, savedSlideLabels(), manifest.counts, "slideLabels");
    out.songUsage = readSongUsage(r, in, manifest.counts);

    // The files to copy, each file once, with the first item that uses it, for the report.
    const QString from = in.filePath(kMediaFolder);
    QList<MediaFile> files;
    QHash<QString, QString> owner;
    qint64 needed = 0;
    auto needFile = [&](const QString &file, const QString &whose) {
        if (owner.contains(file))
            return;
        owner.insert(file, whose);
        // Names are hashes. When the export lacks a file, a library file with the same name is that file.
        const QFileInfo source(QDir(from).filePath(file));
        const MediaFile m{file, source.isFile() ? source.size() : QFileInfo(QDir(mediaFolder).filePath(file)).size()};
        files << m;
        if (!inPool(mediaFolder, m))
            needed += m.size;
    };
    for (const MediaAsset &a : std::as_const(assets))
        needFile(a.file, QStringLiteral("Media \"%1\"").arg(a.originalName));
    for (const Presentation &p : std::as_const(out.presentations)) {
        for (qsizetype i = 0; i < p.slides.size(); ++i)
            needFile(p.slides[i].file, QStringLiteral("Presentation \"%1\", slide %2").arg(p.title).arg(i + 1));
    }
    if (r.error = roomError(needed, mediaFolder); !r.error.isEmpty())
        return out;
    QSet<QString> failed;
    const MediaCopy copied = copyMedia(files, from, mediaFolder, true, stop,
                                       [&](const MediaFile &m, const QString &error, bool sourceFailed) {
                                           if (!sourceFailed) {
                                               r.error = QStringLiteral("couldn't copy %1 into the library: %2")
                                                               .arg(owner.value(m.file), error);
                                               return false;
                                           }
                                           r.problems << QStringLiteral("%1: %2").arg(owner.value(m.file), error);
                                           failed.insert(m.file);
                                           return true;
                                       });
    if (copied.cancelled) {
        r.cancelled = true;
        return out;
    }
    if (!r.error.isEmpty())
        return out;
    for (const MediaAsset &a : std::as_const(assets)) {
        if (failed.contains(a.file))
            continue;
        out.media << a;
        if (stopped()) {
            r.cancelled = true;
            return out;
        }
        if (thumbnail && !QFileInfo::exists(QDir(mediaFolder).filePath(thumbnailFile(a.contentHash)))) {
            if (const QString warning = thumbnail(a, mediaFolder); !warning.isEmpty())
                r.warnings << QStringLiteral("Media \"%1\": %2").arg(a.originalName, warning);
        }
    }
    return out;
}

struct LibraryImportWriter::State {
    State(Library &library, LibraryImportResult read)
        : library(library), songs(library), songWriter(songs, ImportWriter::Duplicates::SkipSameIdWarnSameTitle),
          result(std::move(read))
    {
    }

    Library &library;
    SongStore songs;
    ImportWriter songWriter;
    LibraryImportResult result;   // songs' outcomes are in songWriter's report until result()
    QList<std::function<void()>> jobs;   // one per item, in the order they're written
    qsizetype next = 0;
    bool cancelled = false;
    QMap<QString, int> usageNotImported;   // why -> how many song usage entries, over all their writes
    QHash<QUuid, QUuid> remap;   // an export's asset id -> the library's asset with the same file

    // References to an export's asset, rewritten to name the library's asset that has the same file.
    QUuid remapped(const QUuid &asset) const { return remap.value(asset, asset); }
    BackgroundRef remapped(const BackgroundRef &background) const
    {
        const QUuid asset = remap.value(background.mediaAsset());
        return asset.isNull() ? background : BackgroundRef::media(asset);
    }
    void remapOverrides(QJsonObject &overrides) const
    {
        const BackgroundRef background = overrideBackground(overrides);
        if (const BackgroundRef mapped = remapped(background); mapped != background)
            overrides::setBackground(overrides, mapped);
    }

    void writeMedia(const MediaAsset &asset);
    void writeTemplate(Template tmpl);
    void writeSong(ImportFile file);
    void writePresentation(Presentation presentation);
    void writeService(Service service);
    void writeMediaPlaylists(QList<MediaPlaylist> playlists);
    // Each saved list is one setting, so one write saves it. Returns whether that worked.
    template <typename T>
    bool writeSavedList(const SavedListKind<T> &kind, const QList<T> &items, int LibraryImportCounts::*count);
    void writeSongUsage(const QList<SongUsage> &entries);
};

void LibraryImportWriter::State::writeMedia(const MediaAsset &asset)
{
    const MediaStore media(library);
    if (media.load(asset.id)) {
        ++result.alreadyThere.media;
        return;
    }
    // The library has this file under another asset, so the imported items use that asset.
    if (const std::optional<MediaAsset> same = media.findByHash(asset.contentHash)) {
        remap.insert(asset.id, same->id);
        ++result.mediaReused;
        return;
    }
    // Deleting an item that used the same file may have removed it since it was copied.
    if (!QFileInfo(QDir(library.mediaPath()).filePath(asset.file)).isFile()) {
        result.problems << QStringLiteral("Media \"%1\": its file is no longer in the library's media folder")
                               .arg(asset.originalName);
        return;
    }
    if (const MediaStore::Result saved = MediaStore(library).insert(asset); !saved.ok) {
        result.problems << QStringLiteral("Media \"%1\": %2").arg(asset.originalName, saved.error);
        return;
    }
    ++result.imported.media;
}

void LibraryImportWriter::State::writeTemplate(Template tmpl)
{
    if (TemplateStore(library).load(tmpl.id)) {
        ++result.alreadyThere.templates;
        return;
    }
    tmpl.background = remapped(tmpl.background);
    if (const TemplateStore::Result saved = TemplateStore(library).save(tmpl, TemplateStore::Lock::NowOrBusy); !saved.ok) {
        result.problems << QStringLiteral("Template \"%1\": %2").arg(tmpl.name, saved.error);
        return;
    }
    ++result.imported.templates;
}

void LibraryImportWriter::State::writeSong(ImportFile file)
{
    // Counted here as already there, not reported. ImportWriter's own same-id check then only
    // catches an id that the export repeats.
    if (file.song && songs.load(file.song->id)) {
        ++result.alreadyThere.songs;
        return;
    }
    if (Song *song = file.song ? &*file.song : nullptr) {
        song->defaultBackground = remapped(song->defaultBackground);
        song->artwork = remapped(song->artwork);
        for (Group &group : song->groups) {
            group.defaultBackground = remapped(group.defaultBackground);
            for (QJsonObject &slide : group.slideOverrides)
                remapOverrides(slide);
        }
    }
    Library::Transaction tx(library, Library::Transaction::Lock::NowOrBusy);
    if (!tx.ok()) {
        result.problems << QStringLiteral("Song file %1: %2").arg(file.name, notOpened(tx));
        return;
    }
    // Reads the titles again only after another write, such as the media and templates written
    // before the songs or a song the operator saved.
    songWriter.startBatch();
    songWriter.add(std::move(file));
    if (const QString error = tx.commit(); !error.isEmpty())
        songWriter.batchFailed(error);
}

void LibraryImportWriter::State::writePresentation(Presentation presentation)
{
    if (PresentationStore(library).load(presentation.id)) {
        ++result.alreadyThere.presentations;
        return;
    }
    Library::Transaction tx(library, Library::Transaction::Lock::NowOrBusy);
    QString error = tx.ok() ? PresentationStore(library).write(presentation) : notOpened(tx);
    if (error.isEmpty())
        error = tx.commit();
    if (!error.isEmpty()) {
        result.problems << QStringLiteral("Presentation \"%1\": %2").arg(presentation.title, error);
        return;
    }
    ++result.imported.presentations;
}

void LibraryImportWriter::State::writeService(Service service)
{
    if (ServiceStore(library).load(service.id)) {
        ++result.alreadyThere.services;
        return;
    }
    // Kept with a warning, as a song with a title the library has is. A Planning Center re-import
    // updates the older of the two services.
    const std::optional<ServiceSummary> samePlan =
        service.pcoPlanId.isEmpty() ? std::nullopt : ServiceStore(library).findByPcoPlan(service.pcoPlanId);
    service.defaultBackground = remapped(service.defaultBackground);
    for (ServiceItem &item : service.items) {
        if (item.kind == ServiceItem::Kind::Media)
            item.ref = remapped(item.ref);
        remapOverrides(item.overrides);
    }
    if (const ServiceStore::Result saved = ServiceStore(library).save(service, Library::Transaction::Lock::NowOrBusy);
        !saved.ok) {
        result.problems << QStringLiteral("Service \"%1\": %2").arg(service.title, saved.error);
        return;
    }
    ++result.imported.services;
    if (samePlan)
        result.warnings << QStringLiteral("Service \"%1\": its Planning Center plan is already in the library as "
                                          "\"%2\"; both are kept")
                               .arg(service.title, samePlan->title);
}

template <typename T>
bool LibraryImportWriter::State::writeSavedList(const SavedListKind<T> &kind, const QList<T> &items,
                                                int LibraryImportCounts::*count)
{
    const AddedToSavedList r = addToSavedList(library, kind, items);
    if (!r.error.isEmpty())
        result.problems << QStringLiteral("%1: %2").arg(capitalized(kind.many), r.error);
    result.imported.*count = r.added;
    result.alreadyThere.*count = r.alreadyThere;
    return r.error.isEmpty();
}

void LibraryImportWriter::State::writeMediaPlaylists(QList<MediaPlaylist> playlists)
{
    const std::optional<QSet<QUuid>> known = MediaStore(library).ids();
    const SavedList<MediaPlaylist> own = loadSavedList(library, savedMediaPlaylists());
    QSet<QUuid> ownIds;
    QSet<QString> names;   // of the library's playlists and those added, in one case, as the app compares them
    for (const MediaPlaylist &playlist : own.items) {
        ownIds.insert(playlist.id);
        names.insert(playlist.name.toCaseFolded());
    }
    // The library can have a playlist in a newer version's form. Adding the export's copy would put it
    // first, and the newer version would then skip the library's own as a repeat.
    QSet<QUuid> unreadable;
    for (const QJsonValue &stored : own.skipped)
        unreadable.insert(QUuid::fromString(stored["id"].toString()));
    playlists.removeIf([&](const MediaPlaylist &playlist) {
        if (ownIds.contains(playlist.id) || !unreadable.contains(playlist.id))
            return false;
        result.problems << QStringLiteral("Media playlist \"%1\": the library already has it in a form this version "
                                          "can't read, so it wasn't imported").arg(playlist.name);
        return true;
    });
    QStringList sameName;
    for (MediaPlaylist &playlist : playlists) {
        for (QUuid &id : playlist.media)
            id = remapped(id);
        const qsizetype left = playlist.keepOnly(known);
        // Two of the export's assets can match the same library asset. add() then adds it only once.
        playlist.add(std::exchange(playlist.media, {}));
        if (ownIds.contains(playlist.id))
            continue;
        if (left > 0)
            result.problems << QStringLiteral("Media playlist \"%1\": %2 left out, because the import didn't add %3")
                                   .arg(playlist.name, left == 1 ? QStringLiteral("1 file was") : QStringLiteral("%1 files were").arg(left),
                                        left == 1 ? QStringLiteral("it") : QStringLiteral("them"));
        if (const QString name = playlist.name.toCaseFolded(); !names.contains(name))
            names.insert(name);
        else
            sameName << QStringLiteral("Media playlist \"%1\": the library already has a playlist with this name; "
                                       "both are kept").arg(playlist.name);
    }
    if (writeSavedList(savedMediaPlaylists(), playlists, &LibraryImportCounts::mediaPlaylists))
        result.warnings << sameName;
}

void LibraryImportWriter::State::writeSongUsage(const QList<SongUsage> &entries)
{
    const AddedToSavedList r = importSongUsage(library, entries);
    if (!r.error.isEmpty())
        usageNotImported[r.error] += int(entries.size());
    result.imported.songUsage += r.added;
    result.alreadyThere.songUsage += r.alreadyThere;
}

LibraryImportWriter::LibraryImportWriter(Library &library, LibraryExportContents contents)
    : m_state(std::make_unique<State>(library, std::move(contents.result)))
{
    State &s = *m_state;
    if (!s.result.ok())
        return;
    for (const MediaAsset &asset : std::as_const(contents.media))
        s.jobs << [&s, asset] { s.writeMedia(asset); };
    for (const Template &tmpl : std::as_const(contents.templates))
        s.jobs << [&s, tmpl] { s.writeTemplate(tmpl); };
    for (const ImportFile &file : std::as_const(contents.songs))
        s.jobs << [&s, file] { s.writeSong(file); };
    for (const Presentation &presentation : std::as_const(contents.presentations))
        s.jobs << [&s, presentation] { s.writePresentation(presentation); };
    for (const Service &service : std::as_const(contents.services))
        s.jobs << [&s, service] { s.writeService(service); };
    if (!contents.mediaPlaylists.isEmpty())
        s.jobs << [&s, items = contents.mediaPlaylists] { s.writeMediaPlaylists(items); };
    if (!contents.stageMessages.isEmpty())
        s.jobs << [&s, items = contents.stageMessages] {
            s.writeSavedList(savedStageMessages(), items, &LibraryImportCounts::stageMessages);
        };
    if (!contents.props.isEmpty())
        s.jobs << [&s, items = contents.props]() mutable {   // after the media, so `remap` is complete
            for (Prop &prop : items)
                prop.media = s.remapped(prop.media);
            s.writeSavedList(savedProps(), items, &LibraryImportCounts::props);
        };
    if (!contents.macros.isEmpty())
        s.jobs << [&s, items = contents.macros]() mutable {   // after the media too
            for (Macro &macro : items) {
                for (MacroStep &step : macro.steps) {
                    if (const QUuid asset = step.backgroundAsset(); !asset.isNull())
                        step.argument = s.remapped(asset).toString(QUuid::WithoutBraces);
                }
            }
            s.writeSavedList(savedMacros(), items, &LibraryImportCounts::macros);
        };
    if (!contents.stageTimers.isEmpty())
        s.jobs << [&s, items = contents.stageTimers] {
            s.writeSavedList(savedStageTimers(), items, &LibraryImportCounts::stageTimers);
        };
    if (!contents.slideLabels.isEmpty())
        s.jobs << [&s, items = contents.slideLabels] {
            s.writeSavedList(savedSlideLabels(), items, &LibraryImportCounts::slideLabels);
        };
    for (qsizetype i = 0; i < contents.songUsage.size(); i += kUsagePerWrite)
        s.jobs << [&s, entries = contents.songUsage.mid(i, kUsagePerWrite)] { s.writeSongUsage(entries); };
}

LibraryImportWriter::~LibraryImportWriter() = default;

bool LibraryImportWriter::writeNext()
{
    State &s = *m_state;
    if (s.cancelled || s.next == s.jobs.size())
        return false;
    s.jobs[s.next++]();
    return true;
}

void LibraryImportWriter::cancel()
{
    m_state->cancelled = true;
}

LibraryImportResult LibraryImportWriter::result() const
{
    const State &s = *m_state;
    LibraryImportResult r = s.result;
    const SongImportReport &songs = s.songWriter.report();
    r.imported.songs = int(songs.imported.size());
    for (const auto &list : {songs.skipped, songs.failed}) {
        for (const auto &[file, why] : list)
            r.problems << QStringLiteral("Song file %1: %2").arg(file, why);
    }
    for (const auto &[why, count] : s.usageNotImported.asKeyValueRange())
        r.problems << QStringLiteral("%1: %2").arg(countOf(count, exportedSongUsage().one, exportedSongUsage().many), why);
    r.warnings << songs.warnings;
    r.cancelled = r.cancelled || (s.cancelled && s.next < s.jobs.size());
    return r;
}

LibraryImportResult importLibrary(const QString &folder, Library &library, const std::atomic_bool *stop)
{
    LibraryImportWriter writer(library, readLibraryExport(folder, library.mediaPath(), stop));
    while (writer.writeNext()) {
    }
    return writer.result();
}

} // namespace visualis
