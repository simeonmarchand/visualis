#include "library/librarybackup.h"
#include "library/backup.h"
#include "library/library.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "output/outputcontroller.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QQmlEngine>
#include <QSettings>
#include <QThread>

#include <atomic>
#include <chrono>

#ifdef Q_OS_MACOS
#include <sys/resource.h>
#endif

using namespace std::chrono_literals;
using visualis::BackupSchedule;

namespace {

const QString kFolderKey = QStringLiteral("backup/folder");
const QString kScheduleKey = QStringLiteral("backup/schedule");
const QString kKeepKey = QStringLiteral("backup/keep");
const QStringList kSchedules = {QStringLiteral("off"), QStringLiteral("daily"), QStringLiteral("weekly")};

BackupSchedule scheduleFor(const QString &name)
{
    return name == u"daily" ? BackupSchedule::Daily : name == u"weekly" ? BackupSchedule::Weekly : BackupSchedule::Off;
}

// Lets the outputs' video reads go first on a shared disk, as Time Machine does (#350).
void yieldDiskToOthers()
{
#ifdef Q_OS_MACOS
    setiopolicy_np(IOPOL_TYPE_DISK, IOPOL_SCOPE_THREAD, IOPOL_THROTTLE);
#endif
}

} // namespace

struct LibraryBackup::Run {
    struct State {
        std::atomic_bool stop = false;
        // Written by the worker before it finishes; read after.
        visualis::BackupResult result;
        bool backedUp = false;    // false when the schedule said none was due
        QDateTime last;           // the newest backup's time, or invalid
    };
    QThread *thread = nullptr;
    std::shared_ptr<State> state = std::make_shared<State>();
    Mode mode = Mode::StatusOnly;
    QString folder;
};

LibraryBackup::LibraryBackup(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
{
    QSettings settings;
    m_folder = settings.value(kFolderKey).toString();
    m_schedule = settings.value(kScheduleKey).toString();
    if (!kSchedules.contains(m_schedule))
        m_schedule = kSchedules.first();
    m_keep = std::clamp(settings.value(kKeepKey, kDefaultKeep).toInt(), 1, kMaxKeep);

    connect(this, &LibraryBackup::runningChanged, this, &LibraryBackup::canBackUpChanged);
    connect(this, &LibraryBackup::settingsChanged, this, &LibraryBackup::canBackUpChanged);
    if (m_songs)
        connect(m_songs, &SongLibrary::libraryChanged, this, &LibraryBackup::canBackUpChanged);
    m_timer.setInterval(15min);
    connect(&m_timer, &QTimer::timeout, this, &LibraryBackup::checkSchedule);
    m_timer.start();
    start(Mode::StatusOnly);
}

LibraryBackup::~LibraryBackup()
{
    if (!m_run)
        return;
    // The worker checks between chunks of a copy, so this returns quickly; what it leaves
    // half-made is removed by the next backup.
    m_run->state->stop = true;
    m_run->thread->wait();
    delete m_run->thread;
}

LibraryBackup *LibraryBackup::create(QQmlEngine *qml, QJSEngine *)
{
    auto *backup = new LibraryBackup(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
    QPointer<visualis::LiveState> live = qml->singletonInstance<visualis::LiveState *>("Visualis.Ui", "LiveState");
    QPointer<OutputController> outputs = qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
    // Live: an output is up and a slide or a background is on it.
    backup->setLiveCheck([live, outputs] {
        if (!live || !outputs || outputs->onDisplay().isEmpty())
            return false;
        const bool slide = live->hasSlide() && !live->textCleared();
        const bool background = !live->backgroundId().isEmpty() && !live->backgroundCleared();
        return slide || background;
    });
    return backup;
}

bool LibraryBackup::setFolder(const QUrl &folder)
{
    const QString path = QDir::cleanPath(folder.toLocalFile());
    if (!folder.isLocalFile() || !QFileInfo(path).isDir())
        return false;
    if (path != m_folder) {
        m_folder = path;
        QSettings().setValue(kFolderKey, m_folder);
        m_lastBackup.clear();
        m_report.clear();
        m_failed = false;
        emit settingsChanged();
        emit reportChanged();
        start(Mode::StatusOnly);
    }
    return true;
}

void LibraryBackup::setSchedule(const QString &schedule)
{
    if (!kSchedules.contains(schedule) || schedule == m_schedule)
        return;
    m_schedule = schedule;
    QSettings().setValue(kScheduleKey, m_schedule);
    emit settingsChanged();
}

void LibraryBackup::setKeep(int keep)
{
    keep = std::clamp(keep, 1, kMaxKeep);
    if (keep == m_keep)
        return;
    m_keep = keep;
    QSettings().setValue(kKeepKey, m_keep);
    emit settingsChanged();
}

bool LibraryBackup::running() const
{
    return m_queued || (m_run && m_run->mode != Mode::StatusOnly);
}

bool LibraryBackup::canBackUp() const
{
    return !running() && !m_folder.isEmpty() && m_songs && m_songs->library();
}

bool LibraryBackup::backUpNow()
{
    return start(Mode::Now);
}

bool LibraryBackup::checkSchedule()
{
    if (scheduleFor(m_schedule) == BackupSchedule::Off || (m_isLive && m_isLive()))
        return false;
    return start(Mode::IfDue);
}

bool LibraryBackup::start(Mode mode)
{
    if (running() || m_folder.isEmpty() || !m_songs || !m_songs->library())
        return false;
    if (m_run) {
        // Reading the newest backup's time; finish() starts this after it. A second read
        // isn't needed: finish() reads again if the folder changed.
        if (mode == Mode::StatusOnly)
            return false;
        m_queued = mode;
        emit runningChanged();
        return true;
    }
    const visualis::Library *library = m_songs->library();
    m_run = std::make_unique<Run>();
    m_run->mode = mode;
    m_run->folder = m_folder;
    m_run->thread = QThread::create([state = m_run->state, mode, database = library->databasePath(),
                                     media = library->mediaPath(), folder = m_folder, keep = m_keep,
                                     schedule = scheduleFor(m_schedule)] {
        yieldDiskToOthers();
        const QList<visualis::BackupEntry> backups = visualis::listBackups(folder);
        state->last = backups.isEmpty() ? QDateTime() : backups.first().created;
        const QDateTime now = QDateTime::currentDateTimeUtc();
        if (mode == Mode::StatusOnly || (mode == Mode::IfDue && !visualis::backupDue(schedule, state->last, now)))
            return;
        state->backedUp = true;
        state->result = visualis::backUpLibrary(database, media, folder, keep, now, &state->stop);
        if (state->result.ok())
            state->last = now;
    });
    connect(m_run->thread, &QThread::finished, this, &LibraryBackup::finish);
    m_run->thread->start(QThread::LowPriority);
    emit runningChanged();
    return true;
}

void LibraryBackup::finish()
{
    std::unique_ptr<Run> run = std::move(m_run);
    run->thread->wait();   // already finished: returns at once
    delete run->thread;
    const std::optional<Mode> queued = std::exchange(m_queued, std::nullopt);
    if (run->mode != Mode::StatusOnly || queued)
        emit runningChanged();
    if (queued) {
        start(*queued);
        return;
    }
    // The folder changed while it ran: what it found is about the old one.
    if (run->folder != m_folder) {
        start(Mode::StatusOnly);
        return;
    }
    const Run::State &s = *run->state;
    m_lastBackup = s.last.isValid() ? QLocale().toString(s.last.toLocalTime(), QLocale::ShortFormat) : QString();
    if (s.backedUp) {
        m_failed = !s.result.ok();
        if (s.result.cancelled)
            m_report = tr("The backup was stopped.");
        else if (m_failed)
            m_report = tr("The backup failed: %1").arg(s.result.error);
        else if (s.result.filesCopied == 0)
            m_report = tr("Backed up. No new media to copy.");
        else if (s.result.filesCopied == 1)
            m_report = tr("Backed up, with 1 new media file.");
        else
            m_report = tr("Backed up, with %1 new media files.").arg(s.result.filesCopied);
    }
    emit reportChanged();
}
