#include "library/libraryimporter.h"
#include "library/library.h"
#include "library/libraryimport.h"
#include "library/songlibrary.h"
#include "media/mediafiles.h"
#include "media/mediaprobe.h"

#include <QDir>
#include <QElapsedTimer>
#include <QQmlEngine>

#include <utility>

namespace {

QString countsText(const visualis::LibraryImportCounts &c)
{
    return LibraryImporter::tr("%1, %2, %3, %4, %5, %6, %7, %8, %9, %10, %11 and %12")
        .arg(countText(c.songs, LibraryImporter::tr("%1 song"), LibraryImporter::tr("%1 songs")),
             countText(c.services, LibraryImporter::tr("%1 service"), LibraryImporter::tr("%1 services")),
             countText(c.templates, LibraryImporter::tr("%1 template"), LibraryImporter::tr("%1 templates")),
             countText(c.presentations, LibraryImporter::tr("%1 presentation"), LibraryImporter::tr("%1 presentations")),
             countText(c.media, LibraryImporter::tr("%1 media file"), LibraryImporter::tr("%1 media files")),
             countText(c.mediaPlaylists, LibraryImporter::tr("%1 media playlist"), LibraryImporter::tr("%1 media playlists")),
             countText(c.stageMessages, LibraryImporter::tr("%1 stage message"), LibraryImporter::tr("%1 stage messages")),
             countText(c.props, LibraryImporter::tr("%1 prop"), LibraryImporter::tr("%1 props")),
             countText(c.macros, LibraryImporter::tr("%1 macro"), LibraryImporter::tr("%1 macros")),
             countText(c.stageTimers, LibraryImporter::tr("%1 stage timer"), LibraryImporter::tr("%1 stage timers")),
             countText(c.slideLabels, LibraryImporter::tr("%1 slide label"), LibraryImporter::tr("%1 slide labels")),
             countText(c.songUsage, LibraryImporter::tr("%1 song usage entry"), LibraryImporter::tr("%1 song usage entries")));
}

// `libraryChanged` says that opening another library, or restoring this one, ended the import.
QString importReport(const visualis::LibraryImportResult &r, bool libraryChanged)
{
    if (!r.error.isEmpty())
        return LibraryImporter::tr("The import failed: %1").arg(r.error);
    QStringList lines;
    if (libraryChanged) {
        // The import's rows are in the library that was open, or, after a restore, only in the
        // backup the restore made first. Importing again would add to whatever library is open.
        lines << LibraryImporter::tr("The import stopped because another library was opened, or this one was "
                                     "restored from a backup. It had added %1 to the library that was open. To "
                                     "finish, open the library you want the export in, then import the folder again.")
                     .arg(countsText(r.imported));
    } else if (r.cancelled) {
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

LibraryImporter::LibraryImporter(SongLibrary *songs, QObject *parent) : QObject(parent), m_songs(songs)
{
    m_writeTimer.setInterval(0);
    connect(&m_writeTimer, &QTimer::timeout, this, &LibraryImporter::writeSome);
    if (m_songs) {
        // The import writes into the library it started in. Opening another library, or restoring
        // this one, ends the import, and the lists of the new library have nothing to reload.
        connect(m_songs, &SongLibrary::libraryChanged, this, [this] {
            if (m_worker || m_writer)
                m_libraryChanged = true;
            if (m_worker) {
                m_worker->stop();
            } else if (m_writer) {
                m_writer->cancel();
                finish(m_writer->result(), false);
            }
        });
    }
}

// Quitting during an import stops the worker and waits for it, as LibraryWorker describes. A
// file the import copied that has no row yet is removed the next time the library opens.
LibraryImporter::~LibraryImporter() = default;

LibraryImporter *LibraryImporter::create(QQmlEngine *qml, QJSEngine *)
{
    return new LibraryImporter(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
}

bool LibraryImporter::importFrom(const QUrl &folder)
{
    if (m_worker || m_writer || !folder.isLocalFile() || !m_songs || !m_songs->library())
        return false;
    m_libraryChanged = false;
    m_read = std::make_shared<visualis::LibraryExportContents>();
    m_worker = std::make_unique<LibraryWorker>(
        [read = m_read, media = m_songs->library()->mediaPath(),
         from = QDir::cleanPath(folder.toLocalFile())](const std::atomic_bool &stop) {
            *read = visualis::readLibraryExport(from, media, &stop, makeThumbnail);
        },
        m_beforeRead);
    connect(m_worker.get(), &LibraryWorker::finished, this, &LibraryImporter::startWriting);
    m_status = Status::Running;
    emit statusChanged();
    return true;
}

void LibraryImporter::cancel()
{
    if (m_worker)
        m_worker->stop();
    if (m_writer)
        m_writer->cancel();
}

bool LibraryImporter::needsLook() const
{
    switch (m_status) {
    case Status::Idle:
    case Status::Running:
        return false;
    case Status::Done:
        return m_hasProblems;
    case Status::Failed:
        return true;
    case Status::Cancelled:
        return m_libraryChanged;   // otherwise the operator cancelled it
    }
    return false;
}

void LibraryImporter::startWriting()
{
    // Stopped by cancel(), or by another library opening. In that case the library it read for is gone.
    const bool stopped = m_worker->stopping();
    m_worker.reset();   // the job has returned: no wait
    visualis::LibraryExportContents read = std::move(*std::exchange(m_read, {}));
    if (stopped || !m_songs->library()) {
        read.result.cancelled = true;
        finish(read.result, false);
        return;
    }
    if (!read.result.ok()) {   // refused, or a copy into the library failed: nothing to write
        finish(read.result, false);
        return;
    }
    m_writer = std::make_unique<visualis::LibraryImportWriter>(*m_songs->library(), std::move(read));
    m_writeTimer.start();
    emit writingChanged();
}

void LibraryImporter::writeSome()
{
    QElapsedTimer budget;
    budget.start();
    bool more = true;
    while (more && budget.elapsed() < SongLibrary::kSaveBudgetMs)
        more = m_writer->writeNext();
    if (!more)
        finish(m_writer->result(), true);
}

void LibraryImporter::finish(const visualis::LibraryImportResult &result, bool wrote)
{
    m_writeTimer.stop();
    const bool wasWriting = std::exchange(m_writer, nullptr) != nullptr;
    m_report = importReport(result, m_libraryChanged);
    m_hasProblems = !result.error.isEmpty() || !result.problems.isEmpty();
    m_hasWarnings = !result.warnings.isEmpty();
    m_status = result.cancelled ? Status::Cancelled : result.ok() ? Status::Done : Status::Failed;
    if (wrote && m_songs)
        m_songs->notifyItemsImported();
    if (wasWriting)
        emit writingChanged();
    emit reportChanged();
    emit statusChanged();
}
