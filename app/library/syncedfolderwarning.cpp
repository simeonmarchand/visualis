#include "library/syncedfolderwarning.h"

#include "library/librarybackup.h"
#include "library/songlibrary.h"

#include <QFutureWatcher>
#include <QLoggingCategory>
#include <QPromise>
#include <QQmlEngine>
#include <QSettings>
#include <QThread>

#include <memory>

Q_STATIC_LOGGING_CATEGORY(lcSynced, "visualis.library.synced")

namespace {

// The folders whose banner the operator dismissed.
const QString kDismissedKey = QStringLiteral("library/syncedFoldersDismissed");

} // namespace

SyncedFolderWarning::SyncedFolderWarning(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
{
    m_liveCheck.setSingleShot(true);
    connect(&m_liveCheck, &QTimer::timeout, this, &SyncedFolderWarning::showBannerUnlessLive);
    connect(m_songs, &SongLibrary::libraryChanged, this, &SyncedFolderWarning::followLibrary);
    followLibrary();
}

SyncedFolderWarning *SyncedFolderWarning::create(QQmlEngine *qml, QJSEngine *)
{
    auto *warning = new SyncedFolderWarning(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
    warning->setLiveCheck(serviceLiveCheck(qml));
    return warning;
}

void SyncedFolderWarning::setCheck(Check check)
{
    m_check = std::move(check);
    startCheck();
}

void SyncedFolderWarning::followLibrary()
{
    const QString folder = m_songs->library() ? m_songs->folder() : QString();
    if (folder == m_folder)
        return;
    m_folder = folder;
    setService(SyncService::None);
    startCheck();
}

void SyncedFolderWarning::startCheck()
{
    if (m_answer) {   // about a library that isn't open any more
        m_answer->disconnect(this);
        m_answer->deleteLater();
        m_answer = nullptr;
    }
    if (!m_check || m_folder.isEmpty())
        return;
    auto promise = std::make_shared<QPromise<SyncService>>();
    m_answer = new QFutureWatcher<SyncService>(this);
    connect(m_answer, &QFutureWatcherBase::finished, this, [this] {
        const SyncService service = m_answer->result();
        m_answer->deleteLater();
        m_answer = nullptr;
        setService(service);
    });
    m_answer->setFuture(promise->future());

    QThread *thread = QThread::create([promise, check = m_check, folder = m_folder] {
        promise->start();
        promise->addResult(check(folder));
        promise->finish();
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
}

void SyncedFolderWarning::setService(SyncService service)
{
    m_liveCheck.stop();
    m_bannerVisible = false;
    m_text.clear();
    if (service != SyncService::None) {
        const QString syncedBy = service == SyncService::ICloud ? tr("iCloud syncs") : tr("a cloud service syncs");
        m_text = tr("The library is in a folder that %1: %2. Media can disappear from this Mac, and the library "
                    "file can be damaged. To move the library, quit Visualis and move the folder in Finder to a "
                    "place that isn't synced, such as your home folder. Then start Visualis and choose the folder "
                    "where it is now.").arg(syncedBy, m_folder);
        qCWarning(lcSynced).noquote() << "the library is in a folder that" << syncedBy << "-" << m_folder;
        if (!QSettings().value(kDismissedKey).toStringList().contains(m_folder))
            showBannerUnlessLive();
    }
    emit changed();
}

void SyncedFolderWarning::showBannerUnlessLive()
{
    if (m_isLive && m_isLive())
        m_quiet.setRemainingTime(m_timing.quiet);
    if (!m_quiet.hasExpired()) {
        m_liveCheck.start(m_timing.liveCheck);
        return;
    }
    m_bannerVisible = true;
    emit changed();
}

void SyncedFolderWarning::dismiss()
{
    if (!m_bannerVisible)
        return;
    QSettings settings;
    settings.setValue(kDismissedKey, settings.value(kDismissedKey).toStringList() << m_folder);
    m_bannerVisible = false;
    emit changed();
}
