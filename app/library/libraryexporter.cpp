#include "library/libraryexporter.h"
#include "library/library.h"
#include "library/libraryexport.h"
#include "library/libraryfiles.h"
#include "library/songlibrary.h"

#include <QDateTime>
#include <QDeadlineTimer>
#include <QDesktopServices>
#include <QDir>
#include <QQmlEngine>
#include <QThread>

namespace {

// `one` and `many` are whole translated phrases, such as tr("%1 song") and tr("%1 songs").
QString countText(int n, const QString &one, const QString &many)
{
    return (n == 1 ? one : many).arg(n);
}

QString exportReport(const visualis::LibraryExportResult &r)
{
    if (r.cancelled)
        return LibraryExporter::tr("The export was cancelled.");
    if (!r.ok())
        return LibraryExporter::tr("The export failed: %1").arg(r.error);
    QString report = LibraryExporter::tr("Exported %1, %2, %3, %4 and %5.")
                         .arg(countText(r.songs, LibraryExporter::tr("%1 song"), LibraryExporter::tr("%1 songs")),
                              countText(r.services, LibraryExporter::tr("%1 service"), LibraryExporter::tr("%1 services")),
                              countText(r.templates, LibraryExporter::tr("%1 template"), LibraryExporter::tr("%1 templates")),
                              countText(r.presentations, LibraryExporter::tr("%1 presentation"),
                                        LibraryExporter::tr("%1 presentations")),
                              countText(r.media, LibraryExporter::tr("%1 media file"), LibraryExporter::tr("%1 media files")));
    if (!r.problems.isEmpty())
        report += u'\n' + LibraryExporter::tr("Some things weren't exported:") + u'\n' + r.problems.join(u'\n');
    return report;
}

} // namespace

// A worker that makes one export. It uses only its lambda captures and `state`, so Visualis can
// quit without waiting for it to finish.
struct LibraryExporter::Run {
    struct State {
        std::atomic_bool stop = false;
        visualis::LibraryExportResult result;   // written by the worker before it finishes
    };
    QThread *thread = nullptr;
    std::shared_ptr<State> state = std::make_shared<State>();
};

LibraryExporter::LibraryExporter(SongLibrary *songs, QObject *parent) : QObject(parent), m_songs(songs) {}

LibraryExporter::~LibraryExporter()
{
    if (!m_run)
        return;
    // Quitting kills a worker that is still running, before it removes its .partial folder, so
    // stop it and wait. A stopped export ends before its next file, or within a chunk of a media
    // file, but a database snapshot can't be stopped part-way, so the wait is bounded. Past it,
    // the folder is left behind.
    m_run->state->stop = true;
    QThread *thread = m_run->thread;
    disconnect(thread, nullptr, this, nullptr);
    if (thread->wait(QDeadlineTimer(kQuitWaitMs))) {
        delete thread;
        return;
    }
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    if (thread->isFinished())
        thread->deleteLater();
}

LibraryExporter *LibraryExporter::create(QQmlEngine *qml, QJSEngine *)
{
    return new LibraryExporter(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

bool LibraryExporter::exportTo(const QUrl &folder)
{
    if (m_run || !folder.isLocalFile() || !m_songs || !m_songs->library())
        return false;
    const visualis::Library &library = *m_songs->library();
    m_run = std::make_unique<Run>();
    m_run->thread = QThread::create([state = m_run->state, before = m_beforeExport, database = library.databasePath(),
                                     media = library.mediaPath(), parent = QDir::cleanPath(folder.toLocalFile())] {
        visualis::yieldDiskToOthers();
        if (before)
            before(state->stop);
        state->result = visualis::exportLibrary(database, media, parent, QDateTime::currentDateTimeUtc(), &state->stop);
    });
    connect(m_run->thread, &QThread::finished, this, &LibraryExporter::finish);
    m_run->thread->start(QThread::LowPriority);
    m_status = Status::Running;
    emit statusChanged();
    return true;
}

void LibraryExporter::cancel()
{
    if (m_run)
        m_run->state->stop = true;
}

void LibraryExporter::showFolder() const
{
    if (!m_folder.isEmpty())
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_folder));
}

void LibraryExporter::finish()
{
    const std::unique_ptr<Run> run = std::move(m_run);
    run->thread->wait();   // already finished: returns at once
    delete run->thread;
    const visualis::LibraryExportResult &result = run->state->result;
    m_report = exportReport(result);
    m_folder = result.folder;
    m_status = result.cancelled ? Status::Cancelled : result.ok() ? Status::Done : Status::Failed;
    emit reportChanged();
    emit statusChanged();
}
