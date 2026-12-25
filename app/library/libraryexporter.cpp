#include "library/libraryexporter.h"
#include "library/library.h"
#include "library/libraryexport.h"
#include "library/songlibrary.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QQmlEngine>
#include <utility>

namespace {

QString exportReport(const visualis::LibraryExportResult &r)
{
    if (r.cancelled)
        return LibraryExporter::tr("The export was cancelled.");
    if (!r.ok())
        return LibraryExporter::tr("The export failed: %1").arg(r.error);
    QString report = LibraryExporter::tr("Exported %1, %2, %3, %4, %5, %6, %7, %8, %9, %10, %11 and %12.")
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
    if (!r.problems.isEmpty())
        report += u'\n' + LibraryExporter::tr("Some things weren't exported:") + u'\n' + r.problems.join(u'\n');
    return report;
}

} // namespace

LibraryExporter::LibraryExporter(SongLibrary *songs, QObject *parent) : QObject(parent), m_songs(songs) {}

LibraryExporter::~LibraryExporter() = default;

LibraryExporter *LibraryExporter::create(QQmlEngine *qml, QJSEngine *)
{
    return new LibraryExporter(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

bool LibraryExporter::exportTo(const QUrl &folder)
{
    if (m_worker || !folder.isLocalFile() || !m_songs || !m_songs->library())
        return false;
    const visualis::Library &library = *m_songs->library();
    m_result = std::make_shared<visualis::LibraryExportResult>();
    m_worker = std::make_unique<LibraryWorker>(
        [result = m_result, database = library.databasePath(), media = library.mediaPath(),
         parent = QDir::cleanPath(folder.toLocalFile())](const std::atomic_bool &stop) {
            *result = visualis::exportLibrary(database, media, parent, QDateTime::currentDateTimeUtc(), &stop);
        },
        m_beforeExport);
    connect(m_worker.get(), &LibraryWorker::finished, this, &LibraryExporter::finish);
    m_status = Status::Running;
    emit statusChanged();
    return true;
}

void LibraryExporter::cancel()
{
    if (m_worker)
        m_worker->stop();
}

void LibraryExporter::showFolder() const
{
    if (!m_folder.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_folder));
}

void LibraryExporter::finish()
{
    m_worker.reset();   // the job has returned: no wait
    const visualis::LibraryExportResult result = *std::exchange(m_result, {});
    m_report = exportReport(result);
    m_folder = result.folder;
    m_status = result.cancelled ? Status::Cancelled : result.ok() ? Status::Done : Status::Failed;
    emit reportChanged();
    emit statusChanged();
}
