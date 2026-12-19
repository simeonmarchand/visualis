#include "library/libraryrestore.h"
#include "library/library.h"
#include "library/librarybackup.h"
#include "library/songlibrary.h"

#include <QDateTime>
#include <QFileInfo>
#include <QLocale>
#include <QQmlEngine>
#include <QThread>

#include <utility>

namespace {

QString count(int n, const QString &one, const QString &many)
{
    return n == 1 ? QStringLiteral("1 ") + one : QStringLiteral("%1 %2").arg(n).arg(many);
}

// "2 songs, 1 service, 3 media files and 0 presentations"
QString describe(const visualis::LibraryCounts &c)
{
    return LibraryRestore::tr("%1, %2, %3 and %4")
        .arg(count(c.songs, QStringLiteral("song"), QStringLiteral("songs")),
             count(c.services, QStringLiteral("service"), QStringLiteral("services")),
             count(c.media, QStringLiteral("media file"), QStringLiteral("media files")),
             count(c.presentations, QStringLiteral("presentation"), QStringLiteral("presentations")));
}

QString when(const QDateTime &created)
{
    return QLocale().toString(created.toLocalTime(), QLocale::ShortFormat);
}

QString confirmationText(const visualis::BackupSummary &backup, bool thisLibrary, const visualis::LibraryCounts &now)
{
    QStringList lines{LibraryRestore::tr("Restore the backup from %1?").arg(when(backup.created))};
    lines << (backup.beforeRestore ? LibraryRestore::tr("It's a library as it was just before a restore.")
              : thisLibrary        ? LibraryRestore::tr("It's a backup of this library.")
                                   : LibraryRestore::tr("It's a backup of another library, such as one from another Mac."));
    lines << LibraryRestore::tr("The backup has %1. This library has %2, and all of it will be replaced.")
                 .arg(describe(backup.counts), describe(now));
    if (backup.missingMedia > 0)
        lines << LibraryRestore::tr("%1 of the backup's media files aren't in the backup folder. Their items will show as "
                                    "missing media.")
                     .arg(backup.missingMedia);
    lines << LibraryRestore::tr("Visualis backs up this library first, so you can restore it again.");
    return lines.join(u"\n\n");
}

} // namespace

LibraryRestore::LibraryRestore(SongLibrary *songs, LibraryBackup *backup, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
    , m_backup(backup)
{
    connect(this, &LibraryRestore::runningChanged, this, &LibraryRestore::canRestoreChanged);
    if (m_backup)
        connect(m_backup, &LibraryBackup::canBackUpChanged, this, &LibraryRestore::canRestoreChanged);
    if (m_songs) {
        connect(m_songs, &SongLibrary::libraryChanged, this, &LibraryRestore::canRestoreChanged);
        connect(m_songs, &SongLibrary::libraryChanged, this, [this] {
            // The inspected backup was compared with the library that was open.
            setConfirmation({});
            // What a restore stopped by a quit left behind.
            if (!running() && m_songs->library())
                visualis::discardRestore(m_songs->library()->folder());
        });
    }
}

LibraryRestore::~LibraryRestore()
{
    // A worker still copying stops; one backing up the closed library finishes on its own.
    *m_stop = true;
}

LibraryRestore *LibraryRestore::create(QQmlEngine *qml, QJSEngine *)
{
    return new LibraryRestore(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                              qml->singletonInstance<LibraryBackup *>("Visualis.Ui", "LibraryBackup"));
}

bool LibraryRestore::canRestore() const
{
    return !running() && m_songs && m_songs->library() && m_backup && !m_backup->folder().isEmpty()
           && !m_backup->running();
}

template <typename Result>
void LibraryRestore::onWorker(const QString &status, std::function<Result()> work, std::function<void(Result)> done)
{
    auto result = std::make_shared<Result>();
    QThread *thread = QThread::create([result, work = std::move(work)] { *result = work(); });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, result, done = std::move(done)] {
        m_status.clear();
        done(std::move(*result));
        if (m_status.isEmpty())   // `done` started no other step
            emit runningChanged();
    });
    m_status = status;
    emit runningChanged();
    thread->start(QThread::LowPriority);
}

bool LibraryRestore::inspect(const QString &backup)
{
    if (!canRestore())
        return false;
    if (m_backup->serviceLive()) {
        end(tr("A service is live. Restore the library after the service."), true);
        return false;
    }
    setConfirmation({});
    end({}, false);
    m_backupPath = backup;
    onWorker<visualis::BackupSummary>(
        tr("Reading the backup…"), [backup] { return visualis::inspectBackup(backup); },
        [this](const visualis::BackupSummary &summary) {
            visualis::Library *library = m_songs->library();
            if (!summary.ok()) {
                end(tr("This backup can't be restored: %1").arg(summary.error), true);
            } else if (library) {
                m_summary = summary;
                setConfirmation(confirmationText(summary, summary.libraryId == visualis::backupLibraryId(*library),
                                                 visualis::countLibrary(*library)));
            }
        });
    return true;
}

bool LibraryRestore::restore()
{
    if (m_confirmation.isEmpty() || !canRestore())
        return false;
    setConfirmation({});
    if (m_backup->serviceLive()) {
        end(tr("A service is live. Restore the library after the service."), true);
        return false;
    }
    m_backup->setHeld(true);
    m_libraryFolder = m_songs->library()->folder();
    *m_stop = false;
    onWorker<visualis::RestoreResult>(
        tr("Copying the backup…"),
        [backup = m_backupPath, folder = m_libraryFolder, stop = m_stop] {
            return visualis::stageRestore(backup, folder, stop.get());
        },
        [this](const visualis::RestoreResult &result) { staged(result); });
    return true;
}

void LibraryRestore::cancel()
{
    setConfirmation({});
}

void LibraryRestore::staged(const visualis::RestoreResult &result)
{
    if (!result.ok()) {
        end(result.cancelled ? tr("The restore was stopped. The library wasn't changed.")
                             : tr("The restore failed: %1. The library wasn't changed.").arg(result.error),
            true);
        return;
    }
    visualis::Library *library = m_songs->library();
    const QString id = library && library->folder() == m_libraryFolder ? visualis::backupLibraryId(*library) : QString();
    QString stopped;
    if (m_backup->serviceLive())
        stopped = tr("The restore stopped because a service went live. The library wasn't changed.");
    else if (!library || library->folder() != m_libraryFolder)
        stopped = tr("The restore stopped because another library was opened.");
    else if (id.isEmpty())
        stopped = tr("The restore stopped: another program is using the library. The library wasn't changed.");
    if (!stopped.isEmpty()) {
        visualis::discardRestore(m_libraryFolder);
        end(stopped, true);
        return;
    }
    m_staged = result;
    visualis::BackupSource before{library->databasePath(), library->mediaPath(), id};
    before.beforeRestore = true;
    // Closed, so the backup is the library exactly as it's replaced: no edit lands in between.
    m_songs->closeLibrary();
    using Outcome = std::pair<visualis::BackupResult, QString>;
    onWorker<Outcome>(
        tr("Backing up the library as it is, then replacing it…"),
        [before, backupFolder = m_backup->folder(), keep = m_backup->keep(), folder = m_libraryFolder] {
            const visualis::BackupResult made = visualis::backUpLibrary(before, backupFolder, keep, QDateTime::currentDateTimeUtc());
            if (!made.ok()) {
                visualis::discardRestore(folder);
                return Outcome{made, QString()};
            }
            const QString error = visualis::finishRestore(folder);
            if (!error.isEmpty())
                visualis::discardRestore(folder);
            return Outcome{made, error};
        },
        [this](const Outcome &outcome) { swapped(outcome.first, outcome.second); });
}

void LibraryRestore::swapped(const visualis::BackupResult &before, const QString &error)
{
    m_songs->openLibrary(m_libraryFolder);
    if (!before.ok()) {
        end(tr("The restore stopped because the library couldn't be backed up first. It wasn't changed. %1")
                .arg(before.cancelled ? QString() : before.error),
            true);
        return;
    }
    if (!error.isEmpty()) {
        end(tr("The restore failed: %1. The library wasn't changed.").arg(error), true);
        return;
    }
    if (!m_songs->library()) {
        end(tr("The backup was restored, but the library couldn't be opened: %1").arg(m_songs->error()), true);
        return;
    }
    QString report = tr("Restored the backup from %1: %2. To undo this, restore the backup from %3.")
                         .arg(when(m_summary.created), describe(m_staged.counts),
                              QFileInfo(before.snapshot).fileName());
    if (m_staged.mediaMissing > 0)
        report += u' ' + tr("%1 media files were missing or damaged in the backup folder. Their items show as missing media.")
                             .arg(m_staged.mediaMissing);
    end(report, false);
}

void LibraryRestore::end(const QString &report, bool failed)
{
    m_backup->setHeld(false);
    m_report = report;
    m_failed = failed;
    emit reportChanged();
}

void LibraryRestore::setConfirmation(const QString &confirmation)
{
    if (confirmation == m_confirmation)
        return;
    m_confirmation = confirmation;
    emit confirmationChanged();
}
