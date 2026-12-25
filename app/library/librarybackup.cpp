#include "library/librarybackup.h"
#include "library/library.h"
#include "library/libraryfiles.h"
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

#include <algorithm>
#include <chrono>
#include <iterator>

using namespace std::chrono_literals;
using visualis::BackupSchedule;

namespace {

const QString kFolderKey = QStringLiteral("backup/folder");
const QString kScheduleKey = QStringLiteral("backup/schedule");
const QString kKeepKey = QStringLiteral("backup/keep");

// The names QSettings and QML use for each schedule.
struct ScheduleName {
    BackupSchedule schedule;
    const char *name;
};
constexpr ScheduleName kSchedules[] = {
    {BackupSchedule::Off, "off"},
    {BackupSchedule::Daily, "daily"},
    {BackupSchedule::Weekly, "weekly"},
};

std::optional<BackupSchedule> scheduleNamed(const QString &name)
{
    const auto *it = std::find_if(std::begin(kSchedules), std::end(kSchedules),
                                  [&](const ScheduleName &s) { return name == QLatin1String(s.name); });
    return it == std::end(kSchedules) ? std::nullopt : std::optional(it->schedule);
}

// The outcome of a backup in a line or two, for the operator.
QString backupReport(const visualis::BackupResult &result)
{
    if (result.cancelled)
        return LibraryBackup::tr("The backup was stopped.");
    if (!result.ok())
        return LibraryBackup::tr("The backup failed: %1").arg(result.error);
    QString report = result.filesCopied == 0 ? LibraryBackup::tr("Backed up. No new media to copy.")
                     : result.filesCopied == 1
                         ? LibraryBackup::tr("Backed up, with 1 new media file.")
                         : LibraryBackup::tr("Backed up, with %1 new media files.").arg(result.filesCopied);
    if (!result.cleanupBlockedBy.isEmpty())
        report += u' ' + LibraryBackup::tr("Old media wasn't cleaned up, because the backup in \"%1\" can't be read. "
                                          "If it's no longer needed, move it out of the Visualis Backups folder.")
                             .arg(result.cleanupBlockedBy);
    return report;
}

} // namespace

// A worker that reads the folder or makes a backup. It uses only its lambda captures and
// `state`, so Visualis can quit without waiting for it to finish.
struct LibraryBackup::Run {
    struct State {
        std::atomic_bool stop = false;
        // The worker writes these before it finishes, and they are read only after it finishes.
        visualis::BackupResult result;
        QDateTime last;   // the newest backup's time, or invalid
        QList<visualis::BackupEntry> all;   // every library's
    };
    bool backUp = false;
    bool hasLibrary = false;
    QString folder;
    QString libraryId;
    QString libraryFolder;   // for a report about it after another library opens
    QThread *thread = nullptr;
    std::shared_ptr<State> state = std::make_shared<State>();
};

bool serviceIsLive(const visualis::LiveState &live, const OutputController &outputs)
{
    if (outputs.onDisplay().isEmpty())
        return false;
    const bool slide = live.hasContent();
    const bool background = !live.backgroundId().isEmpty() && !live.backgroundCleared();
    return slide || background || live.hasLowerThird() || live.props()->drawsSomething();
}

std::function<bool()> serviceLiveCheck(QQmlEngine *qml)
{
    QPointer<visualis::LiveState> live = qml->singletonInstance<visualis::LiveState *>("Visualis.Ui", "LiveState");
    QPointer<OutputController> outputs = qml->singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
    return [live, outputs] { return live && outputs && serviceIsLive(*live, *outputs); };
}

QString backupTime(const QDateTime &created)
{
    return QLocale().toString(created.toLocalTime(), QLocale::ShortFormat);
}

LibraryBackup::LibraryBackup(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
{
    QSettings settings;
    m_folder = settings.value(kFolderKey).toString();
    m_schedule = scheduleNamed(settings.value(kScheduleKey).toString()).value_or(BackupSchedule::Off);
    m_keep = std::clamp(settings.value(kKeepKey, kDefaultKeep).toInt(), 1, kMaxKeep);

    connect(this, &LibraryBackup::runningChanged, this, &LibraryBackup::canBackUpChanged);
    connect(this, &LibraryBackup::settingsChanged, this, &LibraryBackup::canBackUpChanged);
    if (m_songs) {
        connect(m_songs, &SongLibrary::libraryChanged, this, &LibraryBackup::canBackUpChanged);
        // In the app this object exists before the library opens: the menu bar uses it.
        connect(m_songs, &SongLibrary::libraryChanged, this, [this] {
            m_lastBackup.clear();
            m_backups.clear();
            setReport({}, false);   // about the library that was open
            m_scheduleProblem.clear();
            checkSchedule();
        });
    }
    m_timer.setInterval(15min);
    connect(&m_timer, &QTimer::timeout, this, &LibraryBackup::checkSchedule);
    m_timer.start();
    // The first check runs at once, not after 15 minutes, because the operator may open Visualis
    // only shortly before a service.
    checkSchedule();
}

LibraryBackup::~LibraryBackup()
{
    if (!m_run)
        return;
    // Visualis leaves the worker to finish on its own. Copying the database or reading a stalled
    // network drive can't be stopped part-way, and quitting must not wait for it. The next backup
    // removes the parts a stopped backup left half-made.
    m_run->state->stop = true;
    QThread *thread = m_run->thread;
    disconnect(thread, nullptr, this, nullptr);
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    if (thread->isFinished())
        thread->deleteLater();
}

LibraryBackup *LibraryBackup::create(QQmlEngine *qml, QJSEngine *)
{
    auto *backup = new LibraryBackup(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
    backup->setLiveCheck(serviceLiveCheck(qml));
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
        m_backups.clear();
        emit settingsChanged();
        setReport({}, false);
        m_scheduleProblem.clear();   // so that the check below reports it again
        // If a backup or a read is running, finish() reads the new folder once it ends.
        checkSchedule();
    }
    return true;
}

QString LibraryBackup::schedule() const
{
    for (const ScheduleName &s : kSchedules) {
        if (s.schedule == m_schedule)
            return QLatin1String(s.name);
    }
    return {};
}

void LibraryBackup::setSchedule(const QString &schedule)
{
    const std::optional<BackupSchedule> named = scheduleNamed(schedule);
    if (!named || *named == m_schedule)
        return;
    m_schedule = *named;
    QSettings().setValue(kScheduleKey, schedule);
    emit settingsChanged();
    if (m_schedule == BackupSchedule::Off)
        reportSchedule({});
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
    return m_backUpAfterRead || (m_run && m_run->backUp);
}

bool LibraryBackup::checking() const
{
    return m_run && !m_run->backUp;
}

bool LibraryBackup::canBackUp() const
{
    return !running() && !m_held && !m_folder.isEmpty() && m_songs && m_songs->library();
}

void LibraryBackup::setHeld(bool held)
{
    if (held == m_held)
        return;
    m_held = held;
    emit canBackUpChanged();
    if (!held)
        checkSchedule();
}

bool LibraryBackup::backUpNow()
{
    if (!canBackUp())
        return false;
    if (m_run)
        m_backUpAfterRead = true;
    else if (!start(true))
        return false;
    emit runningChanged();
    return true;
}

bool LibraryBackup::checkSchedule()
{
    return start(false);
}

bool LibraryBackup::start(bool backUp)
{
    if (m_run || m_held || m_folder.isEmpty() || !m_songs)
        return false;
    visualis::Library *library = m_songs->library();
    if (backUp && !library)
        return false;
    QString id;
    visualis::BackupSource source;
    QString libraryFolder;
    if (library) {
        visualis::NoBackupId problem;
        id = visualis::backupLibraryId(*library, &problem);
        if (id.isEmpty()) {
            if (backUp)
                setReport(tr("The backup couldn't start: %1").arg(problem.why), true);
            else if (m_schedule != BackupSchedule::Off && !problem.busy)
                reportSchedule(tr("Scheduled backups can't run: %1").arg(problem.why));
            return false;
        }
        reportSchedule({});
        source = {library->databasePath(), library->mediaPath(), id};
        libraryFolder = QFileInfo(library->databasePath()).absolutePath();
    }
    m_run = std::make_unique<Run>();
    m_run->backUp = backUp;
    m_run->hasLibrary = (library != nullptr);
    m_run->folder = m_folder;
    m_run->libraryId = id;
    m_run->libraryFolder = libraryFolder;
    m_run->thread = QThread::create([state = m_run->state, backUp, folder = m_folder, keep = m_keep, source] {
        visualis::yieldDiskToOthers();
        if (backUp)
            state->result = visualis::backUpLibrary(source, folder, keep, QDateTime::currentDateTimeUtc(), &state->stop);
        // One dated in the future (the Mac's clock was ahead) isn't the last: it would make every
        // check due.
        const QDateTime now = QDateTime::currentDateTimeUtc();
        state->all = visualis::listBackups(folder);
        if (!source.libraryId.isEmpty()) {
            for (const visualis::BackupEntry &b : state->all) {
                if (b.libraryId == source.libraryId && b.created <= now) {
                    state->last = b.created;
                    break;
                }
            }
        }
    });
    connect(m_run->thread, &QThread::finished, this, &LibraryBackup::finish);
    m_run->thread->start(QThread::LowPriority);
    return true;
}

void LibraryBackup::finish()
{
    const bool wasRunning = running();
    const std::unique_ptr<Run> run = std::move(m_run);
    run->thread->wait();   // already finished: returns at once
    delete run->thread;
    bool backUpNext = std::exchange(m_backUpAfterRead, false);
    // The folder or the library changed while the worker ran. Its results describe the old one,
    // so read again.
    visualis::Library *library = m_songs ? m_songs->library() : nullptr;
    const bool hasLibrary = (library != nullptr);
    const QString currentId = library ? visualis::backupLibraryId(*library) : QString();
    bool startNext = run->folder != m_folder || run->hasLibrary != hasLibrary
        || (hasLibrary && run->libraryId != currentId);
    if (startNext) {
        m_lastBackup.clear();
        m_backups.clear();
        const visualis::BackupResult &result = run->state->result;
        // A backup that failed as another library opened is still the church's to know about.
        if (run->backUp && !result.ok())
            setReport(tr("The backup of the library in %1 failed: %2")
                          .arg(QDir::toNativeSeparators(run->libraryFolder), result.error),
                      true);
        else
            emit reportChanged();
    } else {
        const Run::State &s = *run->state;
        m_lastBackup = s.last.isValid() ? backupTime(s.last) : QString();
        m_backups.clear();
        for (const visualis::BackupEntry &b : s.all)
            m_backups << QVariantMap{{"path", b.path},
                                     {"created", backupTime(b.created)},
                                     {"thisLibrary", !run->libraryId.isEmpty() && b.libraryId == run->libraryId},
                                     {"beforeRestore", b.beforeRestore}};
        if (!run->backUp) {
            if (library) {
                const bool live = m_isLive && m_isLive();
                backUpNext = backUpNext || (!live && visualis::backupDue(m_schedule, s.last, QDateTime::currentDateTimeUtc()));
                startNext = backUpNext;
            }
            emit reportChanged();
        } else {
            setReport(backupReport(s.result), !s.result.ok());
        }
    }
    // A held backup runs when the hold ends.
    if (startNext && !start(backUpNext) && backUpNext) {
        if (!m_held && !m_failed)
            setReport(tr("The backup couldn't start: no library is open."), true);
        // Still refresh the backup list so Settings > Backup can restore an unopenable library (#536).
        start(false);
    }
    if (running() != wasRunning)
        emit runningChanged();
}

void LibraryBackup::reportSchedule(const QString &problem)
{
    if (problem == m_scheduleProblem)
        return;
    // Once the library can be read again, only this problem's own report goes.
    if (!problem.isEmpty())
        setReport(problem, true);
    else if (m_report == m_scheduleProblem)
        setReport({}, false);
    m_scheduleProblem = problem;
}

void LibraryBackup::setReport(const QString &report, bool failed)
{
    m_report = report;
    m_failed = failed;
    emit reportChanged();
}
