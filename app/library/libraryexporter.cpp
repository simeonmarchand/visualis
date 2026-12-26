#include "library/libraryexporter.h"
#include "library/library.h"
#include "library/libraryexport.h"
#include "library/songlibrary.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QQmlEngine>
#include <utility>

namespace {

QString libraryCounts(const visualis::LibraryExportResult &r)
{
    return LibraryExporter::tr("Exported %1, %2, %3, %4, %5, %6, %7, %8, %9, %10, %11 and %12.")
                         .arg(countText(r.songs, LibraryExporter::tr("%1 song"), LibraryExporter::tr("%1 songs")),
                              countText(r.services, LibraryExporter::tr("%1 service"), LibraryExporter::tr("%1 services")),
                              countText(r.templates, LibraryExporter::tr("%1 template"), LibraryExporter::tr("%1 templates")),
                              countText(r.presentations, LibraryExporter::tr("%1 presentation"),
                                        LibraryExporter::tr("%1 presentations")),
                              countText(r.media, LibraryExporter::tr("%1 media file"), LibraryExporter::tr("%1 media files")),
                              countText(r.mediaPlaylists, LibraryExporter::tr("%1 media playlist"),
                                        LibraryExporter::tr("%1 media playlists")),
                              countText(r.stageMessages, LibraryExporter::tr("%1 stage message"), LibraryExporter::tr("%1 stage messages")),
                              countText(r.props, LibraryExporter::tr("%1 prop"), LibraryExporter::tr("%1 props")),
                              countText(r.macros, LibraryExporter::tr("%1 macro"), LibraryExporter::tr("%1 macros")),
                              countText(r.stageTimers, LibraryExporter::tr("%1 stage timer"), LibraryExporter::tr("%1 stage timers")),
                              countText(r.slideLabels, LibraryExporter::tr("%1 slide label"), LibraryExporter::tr("%1 slide labels")),
                              countText(r.songUsage, LibraryExporter::tr("%1 song usage entry"),
                                        LibraryExporter::tr("%1 song usage entries")));
}

// Names only the kinds that were exported: "Exported 1 service, 5 songs and 7 media files."
QString itemCounts(const visualis::LibraryExportResult &r)
{
    QStringList counts;
    const auto add = [&counts](int n, const QString &one, const QString &many) {
        if (n > 0)
            counts << countText(n, one, many);
    };
    add(r.services, LibraryExporter::tr("%1 service"), LibraryExporter::tr("%1 services"));
    add(r.songs, LibraryExporter::tr("%1 song"), LibraryExporter::tr("%1 songs"));
    add(r.presentations, LibraryExporter::tr("%1 presentation"), LibraryExporter::tr("%1 presentations"));
    add(r.templates, LibraryExporter::tr("%1 template"), LibraryExporter::tr("%1 templates"));
    add(r.media, LibraryExporter::tr("%1 media file"), LibraryExporter::tr("%1 media files"));
    const QString last = counts.takeLast();   // never empty: an export that lacks its item fails
    return counts.isEmpty() ? LibraryExporter::tr("Exported %1.").arg(last)
                            : LibraryExporter::tr("Exported %1 and %2.").arg(counts.join(QStringLiteral(", ")), last);
}

// The report of an export that succeeded. `problems` lists what the export left out, one line each.
QString exportReport(const visualis::LibraryExportResult &r, const QStringList &problems)
{
    QString report = r.needs ? itemCounts(r) : libraryCounts(r);
    if (r.needs)
        report += u'\n' + LibraryExporter::tr("To add it to another library, choose File > Import Library… there and pick the "
                                              "folder \"%1\".").arg(QFileInfo(r.folder).fileName());
    if (!problems.isEmpty())
        report += u'\n' + LibraryExporter::tr("Some things weren't exported:") + u'\n' + problems.join(u'\n');
    return report;
}

// The word for what is exported: "library", or the item's kind.
QString exported(const std::optional<visualis::ExportItem::Kind> &kind)
{
    return kind ? visualis::kindName(*kind) : QStringLiteral("library");
}

} // namespace

LibraryExporter::LibraryExporter(SongLibrary *songs, QObject *parent) : ExportJob(parent), m_songs(songs) {}

LibraryExporter::~LibraryExporter() = default;

LibraryExporter *LibraryExporter::create(QQmlEngine *qml, QJSEngine *)
{
    return new LibraryExporter(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

bool LibraryExporter::exportTo(const QUrl &folder)
{
    return start(folder, {});
}

bool LibraryExporter::exportItem(visualis::ExportItem::Kind kind, const QString &id, const QString &title,
                                 const QUrl &folder)
{
    return start(folder, visualis::ExportItem{kind, QUuid::fromString(id), title});
}

bool LibraryExporter::start(const QUrl &folder, const std::optional<visualis::ExportItem> &only)
{
    if (m_worker || !folder.isLocalFile() || !m_songs || !m_songs->library())
        return false;
    m_unsaved = m_songs->unsavedEdits();   // first, because it can save typing that then goes into the export
    const visualis::Library &library = *m_songs->library();
    m_result = std::make_shared<visualis::LibraryExportResult>();
    m_worker = std::make_unique<LibraryWorker>(
        [result = m_result, database = library.databasePath(), media = library.mediaPath(),
         parent = QDir::cleanPath(folder.toLocalFile()), only](const std::atomic_bool &stop) {
            *result = visualis::exportLibrary(database, media, parent, QDateTime::currentDateTimeUtc(), &stop, only);
        },
        m_beforeExport);
    connect(m_worker.get(), &LibraryWorker::finished, this, &LibraryExporter::finish);
    m_kind = only ? std::optional(only->kind) : std::nullopt;
    set({.status = Status::Running,
         .title = tr("Exporting the %1").arg(exported(m_kind)),
         .report = only ? tr("Writing the %1 and what it uses.").arg(exported(m_kind))
                        : tr("Writing songs, services, templates, presentations and media.")});
    return true;
}

void LibraryExporter::cancel()
{
    if (m_worker)
        m_worker->stop();
}

void LibraryExporter::finish()
{
    m_worker.reset();   // the job has returned: no wait
    const visualis::LibraryExportResult result = *std::exchange(m_result, {});
    if (result.cancelled) {
        setCancelled();
        return;
    }
    if (!result.ok()) {
        setFailed(tr("The export failed: %1").arg(result.error));
        return;
    }
    const QStringList problems = result.problems + SongLibrary::unsavedLines(m_unsaved, [&result](const QUuid &id) {
        return !result.needs || result.needs->songs.contains(id) || result.needs->templates.contains(id);
    });
    const QString what = exported(m_kind);
    set({.status = Status::Done,
         .title = tr("%1 exported").arg(what.first(1).toUpper() + what.sliced(1)),
         .report = exportReport(result, problems),
         .folder = result.folder,
         .leftOut = problems.isEmpty() ? QString() : tr("some things weren't exported")});
}
