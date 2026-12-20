#include "library/libraryrestore.h"
#include "library/library.h"
#include "library/librarybackup.h"
#include "library/songlibrary.h"

#include <QDir>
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

QStringList quoted(const QStringList &titles)
{
    QStringList out;
    for (const QString &t : titles)
        out << u'"' + t + u'"';
    return out;
}

// `text` ending with a full stop, unless it ends a sentence already.
QString sentence(const QString &text)
{
    const QString trimmed = text.trimmed();
    return trimmed.endsWith(u'.') || trimmed.endsWith(u'!') || trimmed.endsWith(u'?') ? trimmed : trimmed + u'.';
}

QString liveReport()
{
    return LibraryRestore::tr("A service is live. Restore the library after the service.");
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
        // The inspected backup was compared with the library that was open.
        connect(m_songs, &SongLibrary::libraryChanged, this, [this] { setPending(std::nullopt); });
    }
}

LibraryRestore::~LibraryRestore()
{
    // A worker that is still copying stops. One finishing the restore keeps going until the app
    // exits, which may cut it short. That's safe: the swap is one rename, and the library's next
    // open removes what's left.
    *m_stop = true;
}

LibraryRestore *LibraryRestore::create(QQmlEngine *qml, QJSEngine *)
{
    auto *restore = new LibraryRestore(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"),
                                       qml->singletonInstance<LibraryBackup *>("Visualis.Ui", "LibraryBackup"));
    restore->setLiveCheck(serviceLiveCheck(qml));
    return restore;
}

bool LibraryRestore::isUnopenableRecoverable() const
{
    if (!m_songs || m_songs->library() || m_songs->attemptedFolder().isEmpty())
        return false;
    switch (m_songs->openError()) {
    case visualis::Library::OpenError::Corrupt:
    case visualis::Library::OpenError::TooNew:
    case visualis::Library::OpenError::MigrationFailed:
        return true;
    default:
        return false;
    }
}

QString LibraryRestore::targetFolder() const
{
    if (!m_songs)
        return {};
    if (m_songs->library())
        return m_songs->library()->folder();
    if (isUnopenableRecoverable())
        return m_songs->attemptedFolder();
    return {};
}

bool LibraryRestore::canRestore() const
{
    return !running() && !targetFolder().isEmpty() && m_backup && !m_backup->folder().isEmpty()
           && !m_backup->running();
}

QString LibraryRestore::status() const
{
    switch (m_step) {
    case Step::Idle:
        return {};
    case Step::Inspecting:
        return tr("Reading the backup…");
    case Step::Staging:
        return tr("Copying the backup…");
    case Step::Finishing:
        return m_restoringUnopenable
            ? tr("Moving the unopenable database aside, then replacing it…")
            : tr("Backing up the library as it is, then replacing it…");
    }
    return {};
}

QString LibraryRestore::confirmation() const
{
    if (!m_pending)
        return {};
    const visualis::BackupSummary &backup = m_pending->summary;
    QStringList lines{tr("Restore the backup from %1?").arg(backupTime(backup.created))};
    if (m_pending->unopenable) {
        if (backup.beforeRestore)
            lines << tr("It's a library as it was just before a restore.");
        lines << tr("The backup has %1. It will replace the library in %2, which couldn't be opened.")
                     .arg(describe(backup.counts), QDir::toNativeSeparators(m_pending->targetFolder));
        if (backup.missingMedia > 0)
            lines << tr("Missing from the backup folder: %1 the backup lists. Their items will show as missing media.")
                         .arg(count(backup.missingMedia, QStringLiteral("media file"), QStringLiteral("media files")));
        lines << tr("Visualis moves the unopenable database aside in the library folder before replacing it, so nothing is deleted.");
        return lines.join(u"\n\n");
    }
    lines << (backup.beforeRestore      ? tr("It's a library as it was just before a restore.")
              : m_pending->thisLibrary ? tr("It's a backup of this library.")
                                       : tr("It's a backup of another library, such as one from another Mac."));
    lines << tr("The backup has %1. This library has %2, and all of it will be replaced.")
                 .arg(describe(backup.counts), describe(m_pending->now));
    if (backup.missingMedia > 0)
        lines << tr("Missing from the backup folder: %1 the backup lists. Their items will show as missing media.")
                     .arg(count(backup.missingMedia, QStringLiteral("media file"), QStringLiteral("media files")));
    lines << tr("Visualis backs up this library first, so you can restore it again.");
    return lines.join(u"\n\n");
}

template <typename Result>
void LibraryRestore::onWorker(Step step, std::function<Result()> work, std::function<void(Result)> done)
{
    auto result = std::make_shared<Result>();
    QThread *thread = QThread::create([result, work = std::move(work)] { *result = work(); });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [result, done = std::move(done)] { done(std::move(*result)); });
    m_step = step;
    emit runningChanged();
    thread->start(QThread::LowPriority);
}

bool LibraryRestore::inspect(const QString &backup)
{
    if (!canRestore())
        return false;
    if (serviceLive()) {
        end(liveReport(), true);
        return false;
    }
    setPending(std::nullopt);
    end({}, false);
    onWorker<visualis::BackupSummary>(
        Step::Inspecting, [backup] { return visualis::inspectBackup(backup); },
        [this, backup](const visualis::BackupSummary &summary) {
            visualis::Library *library = m_songs->library();
            if (!summary.ok()) {
                end(tr("This backup can't be restored: %1").arg(sentence(summary.error)), true);
            } else if (library) {
                setPending(Pending{backup, summary, summary.libraryId == visualis::backupLibraryId(*library),
                                   visualis::countLibrary(*library), false, library->folder()});
                end({}, false);
            } else if (isUnopenableRecoverable()) {
                setPending(Pending{backup, summary, false, {}, true, m_songs->attemptedFolder()});
                end({}, false);
            } else {
                end(tr("The library closed while the backup was read. Choose the backup again."), true);
            }
        });
    return true;
}

bool LibraryRestore::restore()
{
    if (!m_pending)
        return false;
    const Pending pending = *m_pending;
    setPending(std::nullopt);
    if (!canRestore()) {
        end(m_backup && m_backup->running() ? tr("A backup started. Restore again when it's done.")
                                            : tr("The library can't be restored now. Choose the backup again."),
            true);
        return false;
    }
    if (serviceLive()) {
        end(liveReport(), true);
        return false;
    }
    m_backup->setHeld(true);
    const bool unopenable = isUnopenableRecoverable();
    m_restoringUnopenable = unopenable;
    const Restoring restoring{targetFolder(), pending.summary.created, unopenable};
    *m_stop = false;
    onWorker<visualis::RestoreResult>(
        Step::Staging,
        [backup = pending.path, folder = restoring.libraryFolder, stop = m_stop, saveCurrentMedia = !unopenable] {
            return visualis::stageRestore(backup, folder, stop.get(), saveCurrentMedia);
        },
        [this, restoring](const visualis::RestoreResult &result) { staged(restoring, result); });
    return true;
}

void LibraryRestore::cancel()
{
    setPending(std::nullopt);
}

void LibraryRestore::staged(const Restoring &restoring, const visualis::RestoreResult &result)
{
    if (!result.ok()) {
        end(result.cancelled ? tr("The restore was stopped. The library wasn't changed.")
                             : tr("The restore failed: %1 The library wasn't changed.").arg(sentence(result.error)),
            true);
        return;
    }
    if (restoring.unopenable) {
        QString stopped;
        if (serviceLive())
            stopped = tr("The restore stopped because a service went live. The library wasn't changed.");
        else if (!isUnopenableRecoverable() || m_songs->attemptedFolder() != restoring.libraryFolder)
            stopped = tr("The restore stopped because another library was opened.");
        if (!stopped.isEmpty()) {
            visualis::discardRestore(restoring.libraryFolder);
            end(stopped, true);
            return;
        }
        const QDateTime now = QDateTime::currentDateTimeUtc();
        onWorker<visualis::FinishResult>(
            Step::Finishing,
            [folder = restoring.libraryFolder, now] {
                return visualis::finishRestoreUnopenable(folder, now);
            },
            [this, restoring, result, now](const visualis::FinishResult &finish) { finished(restoring, result, finish, now); });
        return;
    }
    visualis::Library *library = m_songs->library();
    const bool same = library && library->folder() == restoring.libraryFolder;
    const QString id = same ? visualis::backupLibraryId(*library) : QString();
    QString stopped;
    if (serviceLive())
        stopped = tr("The restore stopped because a service went live. The library wasn't changed.");
    else if (!same)
        stopped = tr("The restore stopped because another library was opened.");
    else if (id.isEmpty())
        stopped = tr("The restore stopped: another program is using the library. The library wasn't changed.");
    // Last, since it saves: edits closing the library would drop, and the backup made before
    // the restore would miss.
    if (stopped.isEmpty()) {
        if (const QStringList held = m_songs->saveHeldEdits(); !held.isEmpty())
            stopped = tr("The restore stopped: another program is using the library, so edits to %1 aren't saved yet. "
                         "The library wasn't changed.")
                          .arg(QLocale().createSeparatedList(quoted(held)));
    }
    if (!stopped.isEmpty()) {
        visualis::discardRestore(restoring.libraryFolder);
        end(stopped, true);
        return;
    }
    // The library is closed, so the backup that finishRestore makes matches the library exactly
    // as it is replaced.
    m_songs->closeLibrary();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    onWorker<visualis::FinishResult>(
        Step::Finishing,
        [folder = restoring.libraryFolder, id, backupFolder = m_backup->folder(), keep = m_backup->keep(), now] {
            return visualis::finishRestore(folder, id, backupFolder, keep, now);
        },
        [this, restoring, result, now](const visualis::FinishResult &finish) { finished(restoring, result, finish, now); });
}

void LibraryRestore::finished(const Restoring &restoring, const visualis::RestoreResult &staged,
                              const visualis::FinishResult &result, const QDateTime &replaced)
{
    if (!result.ok()) {
        QString report = tr("The restore failed: %1 The library wasn't changed.").arg(sentence(result.error));
        if (!restoring.unopenable) {
            m_songs->openLibrary(restoring.libraryFolder);
            if (!m_songs->library())
                report += u' ' + tr("It couldn't be opened again: %1").arg(sentence(m_songs->error()));
        }
        end(report, true);
        return;
    }
    m_songs->openLibrary(restoring.libraryFolder);
    if (!m_songs->library()) {
        end(tr("The backup was restored, but the library couldn't be opened: %1").arg(sentence(m_songs->error())), true);
        return;
    }
    QString report;
    if (!result.movedAside.isEmpty()) {
        report = tr("Restored the backup from %1: %2. The unopenable database was kept as %3.")
                     .arg(backupTime(restoring.created), describe(staged.counts),
                          QFileInfo(result.movedAside).fileName());
    } else if (restoring.unopenable) {
        report = tr("Restored the backup from %1: %2.")
                     .arg(backupTime(restoring.created), describe(staged.counts));
    } else {
        report = tr("Restored the backup from %1: %2. To undo this, restore the backup from %3 marked "
                    "\"Before a restore\".")
                     .arg(backupTime(restoring.created), describe(staged.counts), backupTime(replaced));
    }
    if (staged.mediaMissing > 0)
        report += u' ' + tr("Missing or damaged in the backup folder, so not restored: %1. Their items show as missing media.")
                             .arg(count(staged.mediaMissing, QStringLiteral("media file"), QStringLiteral("media files")));
    end(report, false);
}

void LibraryRestore::end(const QString &report, bool failed)
{
    const bool wasRunning = running();
    m_step = Step::Idle;
    m_restoringUnopenable = false;
    m_report = report;
    m_failed = failed;
    if (m_backup)
        m_backup->setHeld(false);
    emit reportChanged();
    if (wasRunning)
        emit runningChanged();
}

void LibraryRestore::setPending(std::optional<Pending> pending)
{
    if (!pending && !m_pending)
        return;
    m_pending = std::move(pending);
    emit confirmationChanged();
}
