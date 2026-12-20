#include "library/libraryimporter.h"
#include "library/library.h"
#include "library/libraryfiles.h"
#include "library/libraryimport.h"
#include "library/songlibrary.h"
#include "media/mediafiles.h"
#include "media/mediaprobe.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QQmlEngine>
#include <QThread>

#include <utility>

namespace {

// `one` and `many` are whole translated phrases, such as tr("%1 song") and tr("%1 songs").
QString countText(int n, const QString &one, const QString &many)
{
    return (n == 1 ? one : many).arg(n);
}

QString countsText(const visualis::LibraryImportCounts &c)
{
    return LibraryImporter::tr("%1, %2, %3, %4 and %5")
        .arg(countText(c.songs, LibraryImporter::tr("%1 song"), LibraryImporter::tr("%1 songs")),
             countText(c.services, LibraryImporter::tr("%1 service"), LibraryImporter::tr("%1 services")),
             countText(c.templates, LibraryImporter::tr("%1 template"), LibraryImporter::tr("%1 templates")),
             countText(c.presentations, LibraryImporter::tr("%1 presentation"), LibraryImporter::tr("%1 presentations")),
             countText(c.media, LibraryImporter::tr("%1 media file"), LibraryImporter::tr("%1 media files")));
}

QString importReport(const visualis::LibraryImportResult &r)
{
    if (!r.error.isEmpty())
        return LibraryImporter::tr("The import failed: %1").arg(r.error);
    QStringList lines;
    if (r.cancelled) {
        lines << LibraryImporter::tr("The import was cancelled. What it added stays in the library: %1. Import the "
                                     "same folder again to add the rest.")
                     .arg(countsText(r.imported));
    } else {
        lines << LibraryImporter::tr("Added %1 to this library.").arg(countsText(r.imported));
    }
    if (r.alreadyThere != visualis::LibraryImportCounts{})
        lines << LibraryImporter::tr("Already in this library, so left as they are: %1.").arg(countsText(r.alreadyThere));
    if (r.mediaReused > 0)
        lines << countText(r.mediaReused,
                           LibraryImporter::tr("%1 media file was already in this library under another name. The "
                                               "imported items use it."),
                           LibraryImporter::tr("%1 media files were already in this library under other names. The "
                                               "imported items use them."));
    if (!r.problems.isEmpty())
        lines << LibraryImporter::tr("Some things weren't imported:") << r.problems;
    if (!r.warnings.isEmpty())
        lines << LibraryImporter::tr("Imported, but worth a look:") << r.warnings;
    return lines.join(u'\n');
}

// Makes the media pane's thumbnail for a file the import copied, as importing a file does. The
// export leaves thumbnails out.
QString makeThumbnail(const visualis::MediaAsset &asset, const QString &mediaFolder)
{
    const visualis::MediaProbe probe = visualis::probeMedia(QDir(mediaFolder).filePath(asset.file), asset.kind);
    if (probe.thumbnail.isNull())
        return probe.ok() ? QString() : LibraryImporter::tr("no thumbnail: %1").arg(probe.error);
    const QString partial = visualis::saveThumbnailPartial(probe.thumbnail, mediaFolder);
    if (partial.isEmpty())
        return LibraryImporter::tr("no thumbnail could be saved");
    if (const visualis::Publish published = visualis::publishPartial(partial, mediaFolder, visualis::thumbnailFile(asset.contentHash));
        !published.ok())
        return LibraryImporter::tr("no thumbnail: %1").arg(published.error);
    return {};
}

} // namespace

// One import. The worker uses only its lambda captures and `state`, so Visualis can quit without
// waiting for it to finish.
struct LibraryImporter::Run {
    struct State {
        std::atomic_bool stop = false;
        visualis::LibraryExportContents contents;   // written by the worker before it finishes
    };
    QThread *thread = nullptr;
    std::shared_ptr<State> state = std::make_shared<State>();
    std::unique_ptr<visualis::LibraryImportWriter> writer;   // once the worker has finished
};

LibraryImporter::LibraryImporter(SongLibrary *songs, QObject *parent) : QObject(parent), m_songs(songs)
{
    m_writeTimer.setInterval(0);
    connect(&m_writeTimer, &QTimer::timeout, this, &LibraryImporter::writeSome);
    if (m_songs) {
        // The import writes into the library it started in. Another library, or the same one
        // restored, ends it.
        connect(m_songs, &SongLibrary::libraryChanged, this, [this] {
            if (!m_run)
                return;
            m_run->state->stop = true;
            if (m_run->writer) {
                visualis::LibraryImportResult result = m_run->writer->result();
                result.cancelled = true;
                finish(result);
            }
        });
    }
}

LibraryImporter::~LibraryImporter()
{
    if (!m_run || m_run->writer)
        return;
    // Quitting kills a worker that is still running, partway through a media file, so stop it and
    // wait. A file it copied without a row is removed when the library next opens.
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

LibraryImporter *LibraryImporter::create(QQmlEngine *qml, QJSEngine *)
{
    return new LibraryImporter(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

bool LibraryImporter::importFrom(const QUrl &folder)
{
    if (m_run || !folder.isLocalFile() || !m_songs || !m_songs->library())
        return false;
    m_run = std::make_unique<Run>();
    m_run->thread = QThread::create([state = m_run->state, before = m_beforeRead, media = m_songs->library()->mediaPath(),
                                     from = QDir::cleanPath(folder.toLocalFile())] {
        visualis::yieldDiskToOthers();
        if (before)
            before(state->stop);
        state->contents = visualis::readLibraryExport(from, media, &state->stop, makeThumbnail);
    });
    connect(m_run->thread, &QThread::finished, this, &LibraryImporter::startWriting);
    m_run->thread->start(QThread::LowPriority);
    m_status = Status::Running;
    emit statusChanged();
    return true;
}

void LibraryImporter::cancel()
{
    if (!m_run)
        return;
    m_run->state->stop = true;
    if (m_run->writer)
        m_run->writer->cancel();
}

void LibraryImporter::startWriting()
{
    Run &run = *m_run;
    run.thread->wait();   // already finished: returns at once
    delete std::exchange(run.thread, nullptr);
    visualis::LibraryExportContents contents = std::move(run.state->contents);
    // Stopped by cancel(), or by another library opening: then the library it read for is gone.
    if (run.state->stop || !m_songs->library()) {
        visualis::LibraryImportResult result;
        result.error = contents.error;
        result.cancelled = true;
        finish(result);
        return;
    }
    run.writer = std::make_unique<visualis::LibraryImportWriter>(*m_songs->library(), std::move(contents));
    m_writeTimer.start();
}

void LibraryImporter::writeSome()
{
    QElapsedTimer budget;
    budget.start();
    bool more = true;
    while (more && budget.elapsed() < kWriteBudgetMs)
        more = m_run->writer->writeNext();
    if (!more)
        finish(m_run->writer->result());
}

void LibraryImporter::finish(const visualis::LibraryImportResult &result)
{
    m_writeTimer.stop();
    const bool wrote = m_run->writer != nullptr;
    m_run.reset();
    m_report = importReport(result);
    m_status = result.cancelled ? Status::Cancelled : result.ok() ? Status::Done : Status::Failed;
    if (wrote && m_songs)
        m_songs->itemsImported();
    emit reportChanged();
    emit statusChanged();
}
