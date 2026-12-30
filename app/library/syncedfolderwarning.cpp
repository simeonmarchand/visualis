#include "library/syncedfolderwarning.h"

#include "library/librarybackup.h"
#include "library/songlibrary.h"

#include <QFuture>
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
    const quint64 generation = ++m_generation;
    if (m_folder.isEmpty())
        return;
    auto promise = std::make_shared<QPromise<SyncService>>();
    // The continuation runs on this thread. It doesn't run if this object is destroyed first.
    promise->future().then(this, [this, generation](SyncService service) {
        if (generation == m_generation)
            setService(service);
    });
    QThread *thread = QThread::create([promise, check = m_check, folder = m_folder] {
        promise->start();
        promise->addResult(check(folder));
        promise->finish();
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);   // behind the outputs and the operator window
}

void SyncedFolderWarning::setService(SyncService service)
{
    m_service = service;
    const bool synced = service != SyncService::None;
    m_bannerVisible = synced && !QSettings().value(kDismissedKey).toStringList().contains(m_folder)
                      && !(m_isLive && m_isLive());
    if (synced) {
        qCWarning(lcSynced).noquote() << "the library is in a folder synced by"
                                      << (service == SyncService::ICloud ? "iCloud:" : "a cloud service:") << m_folder;
    }
    emit changed();
}

QString SyncedFolderWarning::text() const
{
    if (m_service == SyncService::None)
        return {};
    const QString who = m_service == SyncService::ICloud ? tr("iCloud syncs this folder.")
                                                         : tr("A cloud service syncs this folder.");
    return who + u' '
           + tr("Media can disappear from this Mac, and the library file can be damaged. To move the library, quit "
                "Visualis and move the folder in Finder to a place that isn't synced, such as your home folder. "
                "Then start Visualis and choose the folder where it is now.");
}

QString SyncedFolderWarning::textWithFolder() const
{
    const QString warning = text();
    return warning.isEmpty() ? QString() : tr("The library is in %1.").arg(m_folder) + u' ' + warning;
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
