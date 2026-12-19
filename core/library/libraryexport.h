#pragma once

#include <QDateTime>
#include <QString>
#include <QStringList>
#include <atomic>

namespace visualis {

// Exports the whole library as plain files (#352, plan 5.9), so a church's data never depends on
// this app's database. Unlike a backup (backup.h), which a restore puts back in place of the
// library, an export is readable on its own, and importing it (#540) adds to any library. In the
// chosen folder, the export is one folder, "Visualis Library <yyyy-MM-dd HHmmss>":
//   library.visualis-export.json  written last: {"format": "visualis-library-export",
//                                 "version": 1, "created", "schemaVersion", "counts": {…}}
//   songs/*.visualis-song.json                  songjson.h
//   services/*.visualis-service.json            servicejson.h
//   templates/*.visualis-template.json          templatejson.h; the library's own, not built-ins
//   presentations/*.visualis-presentation.json  {"format": "visualis-presentation",
//                                 "version": 1, "id", "title", "sourcePath", "slides": [{"hash",
//                                 "file", "width", "height", "notes"}], "created", "updated"}
//   media.json                    {"format": "visualis-media", "version": 1, "assets": [{"id",
//                                 "hash", "file", "originalName", "kind", "width", "height",
//                                 "durationMs", "frameRate", "codec", "endAction", "created"}]}
//   media/ab/<hash>.<ext>         the files that assets and presentation slides use, laid out as
//                                 in the library's media/. Thumbnails are left out: they're
//                                 made again from the files.
// Every item keeps its id, so the references between them still hold.

struct LibraryExportResult {
    QString error;        // for the operator; empty on success
    bool cancelled = false;
    QString folder;       // the export's folder, absolute; empty unless ok()
    int songs = 0;
    int services = 0;
    int templates = 0;
    int presentations = 0;
    int media = 0;        // media assets
    // What couldn't be exported, one line each, for the operator. The rest was exported.
    QStringList problems;
    bool ok() const { return error.isEmpty() && !cancelled; }
};

// Exports the library whose database is `databasePath` and media folder `mediaFolder` into a new
// folder inside `parentFolder`. It reads a snapshot of the database, so the library stays open and
// writable meanwhile. A failed or cancelled export removes what it wrote. Safe to call from any
// thread.
LibraryExportResult exportLibrary(const QString &databasePath, const QString &mediaFolder,
                                  const QString &parentFolder, const QDateTime &now,
                                  const std::atomic_bool *stop = nullptr);

} // namespace visualis
