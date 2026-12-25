#pragma once

#include "library/itemexport.h"

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <atomic>
#include <optional>

namespace visualis {

// Exports the library as plain files (#352, plan 5.9), so a church's data never depends on
// this app's database. A restore puts a backup (backup.h) back in place of the library. An export
// is readable on its own, and importing it (#540) adds its items to any library. In the chosen
// folder, the export is one folder, "Visualis Library <yyyy-MM-dd HHmmss>":
//   library.visualis-export.json  written last: {"format": "visualis-library-export",
//                                 "version": 1, "created", "schemaVersion", "counts": {…}}
//   songs/*.visualis-song.json                  songjson.h
//   services/*.visualis-service.json            servicejson.h
//   templates/*.visualis-template.json          templatejson.h, only the library's own, not built-ins
//   presentations/*.visualis-presentation.json  presentationjson.h
//   media-playlists.json          the media playlists (#419), see media/mediaplaylist.h. Left out when
//                                 there are none.
//   stage-messages.json           the saved stage messages (#373), see live/stagemessage.h. Left out
//                                 when there are none.
//   props.json                    the saved props (#376), see live/prop.h. Left out when there are none.
//   macros.json                   the saved macros (#428), see live/macro.h. Left out when there are none.
//   stage-timers.json             the saved stage timers (#372), see live/stagetimer.h. Left out when
//                                 there are none.
//   slide-labels.json             the slide labels (#405), see live/slidelabel.h. It has the built-in
//                                 ones if the library never saved a list. Left out when there are none.
//   song-usage.json               the song usage entries (#378, #565) as recorded, see
//                                 live/songusage.h. Left out when there are no entries.
//   media.json                    every media asset, see mediajson.h
//   media/ab/<hash>.<ext>         the files that assets and presentation slides use, laid out as
//                                 in the library's media/. Thumbnails are left out, because
//                                 they're made again from the files.
// Every item keeps its id, so the references between items still hold.
//
// An export of one service, song, presentation or template (#430) has the same format, so the
// import reads it too. It holds only that item and what it uses (itemexport.h). It has none of the
// lists above except media.json, and its manifest counts them as 0. A presentation in it doesn't say
// which deck file it came from. Its folder is named for the
// item, such as "Visualis Song Amazing Grace <yyyy-MM-dd HHmmss>".

// The names of an export's files and folders, which the import (libraryimport.h) reads.
namespace exportfiles {
inline constexpr char kManifest[] = "library.visualis-export.json";
inline constexpr char kFormat[] = "visualis-library-export";
inline constexpr int kVersion = 1;
inline constexpr char kMediaList[] = "media.json";
inline constexpr char kMediaPlaylists[] = "media-playlists.json";
inline constexpr char kStageMessages[] = "stage-messages.json";
inline constexpr char kProps[] = "props.json";
inline constexpr char kMacros[] = "macros.json";
inline constexpr char kStageTimers[] = "stage-timers.json";
inline constexpr char kSlideLabels[] = "slide-labels.json";
inline constexpr char kSongUsage[] = "song-usage.json";
inline constexpr char kMediaFolder[] = "media";
inline constexpr char kSongs[] = "songs";
inline constexpr char kServices[] = "services";
inline constexpr char kServiceSuffix[] = ".visualis-service.json";
inline constexpr char kTemplates[] = "templates";
inline constexpr char kTemplateSuffix[] = ".visualis-template.json";
inline constexpr char kPresentations[] = "presentations";
inline constexpr char kPresentationSuffix[] = ".visualis-presentation.json";
} // namespace exportfiles

struct LibraryExportResult {
    QString error;        // for the operator; empty on success
    bool cancelled = false;
    QString folder;       // the export's folder, absolute; empty unless ok()
    int songs = 0;
    int services = 0;
    int templates = 0;
    int presentations = 0;
    int media = 0;        // media assets exported with their files
    int mediaPlaylists = 0;
    int stageMessages = 0;
    int props = 0;
    int macros = 0;
    int stageTimers = 0;
    int slideLabels = 0;
    int songUsage = 0;    // song usage entries
    // What couldn't be exported, one line each, for the operator. Everything else was exported. Entries of
    // a saved list that this version can't read are here too, with a line that says they are in the export
    // as stored.
    QStringList problems;
    std::optional<ItemNeeds> needs;   // for a single item's export; empty when the whole library was exported
    bool ok() const { return error.isEmpty() && !cancelled; }
};

// Exports the library whose database is `databasePath` and media folder `mediaFolder` into a new
// folder inside `parentFolder`. It reads a snapshot of the database, so the library stays open and
// writable while it runs. A failed or cancelled export removes what it wrote. Safe to call from
// any thread. With `only`, it exports that item and what it uses, and nothing else. It then fails if it
// can't write the item itself.
LibraryExportResult exportLibrary(const QString &databasePath, const QString &mediaFolder,
                                  const QString &parentFolder, const QDateTime &now,
                                  const std::atomic_bool *stop = nullptr,
                                  const std::optional<ExportItem> &only = {});

} // namespace visualis
