#pragma once

#include "live/slidelabel.h"
#include "live/songusage.h"
#include "live/macro.h"
#include "live/prop.h"
#include "live/stagemessage.h"
#include "live/stagetimer.h"
#include "media/mediaasset.h"
#include "media/mediaplaylist.h"
#include "presentation/presentation.h"
#include "service/service.h"
#include "song/songimport.h"
#include "template/template.h"

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUuid>

#include <atomic>
#include <functional>
#include <memory>

namespace visualis {

class Library;

// Imports a library export (libraryexport.h, #352) into an open library (#540, plan 5.9). An
// import adds the export's items to the library and never changes what's there. It skips an item
// whose id the library already has. The one exception is a built-in slide label. The exported one
// replaces it if the library has never saved its own list (addToSavedList). A restore (backup.h) is
// different. It replaces the library.
//
// It runs in two steps. readLibraryExport reads the export's files and copies its media into the
// library's media folder. It needs no library connection, so it runs on a worker thread. Then a
// LibraryImportWriter writes the items one at a time on the library's thread, in this order: media,
// templates, songs, presentations, services, all the media playlists at once, all the stage messages at
// once, all the stage timers at once, all the slide labels at once, and the song usage entries a few
// hundred at a time. Songs and
// services keep their ids, so the entries still refer to the right ones. The import skips an entry when
// the library already has one for the same song, service and usage day, even if the times differ.

struct LibraryImportCounts {
    int songs = 0;
    int services = 0;
    int templates = 0;
    int presentations = 0;
    int media = 0;
    int mediaPlaylists = 0;
    int stageMessages = 0;
    int props = 0;
    int macros = 0;
    int stageTimers = 0;
    int slideLabels = 0;
    int songUsage = 0;
    bool operator==(const LibraryImportCounts &) const = default;
};

struct LibraryImportResult {
    QString error;        // for the operator; empty unless the export couldn't be read at all
    bool cancelled = false;
    LibraryImportCounts imported;
    // Skipped because the library already has their ids, or already has a song usage entry for the
    // same song, service and day.
    LibraryImportCounts alreadyThere;
    // Media files the library already had under another asset id. The imported items use the
    // library's asset.
    int mediaReused = 0;
    // What wasn't imported, one line each, for the operator.
    QStringList problems;
    // Items imported with something the operator should know, such as a second song with a title
    // the library already has, one line each.
    QStringList warnings;
    bool ok() const { return error.isEmpty() && !cancelled; }
};

// What readLibraryExport read, for a LibraryImportWriter.
struct LibraryExportContents {
    // What reading found: an error, cancelled, the files it couldn't read or copy. The writer
    // starts its result from it.
    LibraryImportResult result;
    QList<MediaAsset> media;   // only those whose files are in the library's media folder now
    QList<Template> templates;
    QList<ImportFile> songs;
    QList<Presentation> presentations;
    QList<Service> services;
    QList<MediaPlaylist> mediaPlaylists;
    StageMessageList stageMessages;
    PropList props;
    MacroList macros;
    QList<StageTimer> stageTimers;
    QList<SlideLabel> slideLabels;
    QList<SongUsage> songUsage;
};

// Called on the worker for each media asset whose file the import put in the library's media
// folder, so the app can make its thumbnail. Returns a warning for the report, or empty.
using MakeThumbnail = std::function<QString(const MediaAsset &asset, const QString &mediaFolder)>;

// Reads the export in `folder` and copies its media files into the library's media folder,
// `mediaFolder`. Each file is named by its hash and checked against it. Refuses a folder that
// has no manifest, which means the export didn't finish, and a folder a newer Visualis wrote.
// A file that can't be read is reported, and the rest of the import goes on. Safe to call from
// any thread.
LibraryExportContents readLibraryExport(const QString &folder, const QString &mediaFolder,
                                        const std::atomic_bool *stop = nullptr, const MakeThumbnail &thumbnail = {});

// Writes what readLibraryExport read into `library`, one item per writeNext(), so the caller can
// spread the writes over the event loop. Each write takes the library's write lock without
// waiting. When another program holds the lock, that item is reported as not imported.
class LibraryImportWriter
{
public:
    LibraryImportWriter(Library &library, LibraryExportContents contents);
    ~LibraryImportWriter();
    LibraryImportWriter(const LibraryImportWriter &) = delete;
    LibraryImportWriter &operator=(const LibraryImportWriter &) = delete;

    // Writes the next item. Returns false when nothing is left.
    bool writeNext();
    // Stops before the next item. From then on the result says the import was cancelled,
    // unless every item was already written.
    void cancel();
    LibraryImportResult result() const;

private:
    struct State;
    std::unique_ptr<State> m_state;
};

// Runs both steps on the calling thread. The tests use it.
LibraryImportResult importLibrary(const QString &folder, Library &library, const std::atomic_bool *stop = nullptr);

} // namespace visualis
