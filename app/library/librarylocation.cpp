#include "library/librarylocation.h"

#include "library/backup.h"
#include "library/library.h"
#include "library/librarybackup.h"
#include "library/libraryrestore.h"
#include "library/songlibrary.h"

#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QPointer>
#include <QQmlEngine>
#include <QSettings>

Q_STATIC_LOGGING_CATEGORY(lcLocation, "visualis.library")

namespace {

const QString kFolderKey = QStringLiteral("library/folder");

bool holdsLibrary(const QString &folder)
{
    return QFileInfo::exists(visualis::Library::databasePath(folder));
}

// Returns a folder right inside `folder` that holds a library, or "". It never looks further down, and it stops
// after 100 folders, because it runs on the GUI thread.
QString libraryInside(const QString &folder)
{
    const QFileInfoList inside = QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot).mid(0, 100);
    for (const QFileInfo &dir : inside) {
        if (holdsLibrary(dir.filePath()) && !visualis::isBackup(dir.filePath()))
            return dir.filePath();
    }
    return {};
}

QString isBackupReport(const QString &folder)
{
    return LibraryLocation::tr("%1 is a backup, not a library. Use a library, then restore the backup into it "
                               "in Settings > Backup.").arg(folder);
}

} // namespace

LibraryLocation::LibraryLocation(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
{
    if (m_songs)
        connect(m_songs, &SongLibrary::libraryChanged, this, &LibraryLocation::updateStep);
}

LibraryLocation *LibraryLocation::create(QQmlEngine *qml, QJSEngine *)
{
    auto *location = new LibraryLocation(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
    location->setLiveCheck(serviceLiveCheck(qml));
    // A restore closes the library for its last step and then opens it again, so a folder chosen
    // meanwhile would be remembered while the old library stayed open.
    QPointer<LibraryRestore> restore = qml->singletonInstance<LibraryRestore *>("Visualis.Ui", "LibraryRestore");
    location->setRestoreCheck([restore] { return restore && restore->running(); });
    return location;
}

void LibraryLocation::openAtLaunch(const QString &defaultFolder, const QString &oldDefaultFolder)
{
    if (!m_songs)
        return;
    const QString folder = QSettings().value(kFolderKey).toString();
    if (!folder.isEmpty() && holdsLibrary(folder)) {
        m_songs->openLibrary(folder);
        return;
    }
    m_defaultFolder = defaultFolder;
    m_oldDefaultFolder = oldDefaultFolder;
    makeOffer();
    if (!folder.isEmpty()) {
        m_missingFolder = folder;
        qCWarning(lcLocation).noquote() << "no library in" << folder << "- not opened, asking for its folder";
    } else if (m_offeredHoldsLibrary) {
        if (m_songs->openLibrary(m_offeredFolder)) {
            QSettings().setValue(kFolderKey, m_offeredFolder);
            qCInfo(lcLocation).noquote() << "library folder:" << m_offeredFolder;
        }
    } else {
        m_firstRun = true;
        qCInfo(lcLocation) << "no library folder chosen yet: first-run setup";
    }
    updateStep();
}

void LibraryLocation::makeOffer()
{
    m_offeredFolder = !holdsLibrary(m_defaultFolder) && holdsLibrary(m_oldDefaultFolder) ? m_oldDefaultFolder
                                                                                         : m_defaultFolder;
    m_offeredHoldsLibrary = holdsLibrary(m_offeredFolder);
    emit offerChanged();
}

bool LibraryLocation::useOffered()
{
    if (m_offeredHoldsLibrary && !holdsLibrary(m_offeredFolder)) {
        setReport(tr("The library in %1 is gone. If it moved, choose its folder.").arg(m_offeredFolder));
        makeOffer();
        return false;
    }
    return use(m_offeredFolder);
}

bool LibraryLocation::use(const QString &folder)
{
    if (!m_songs || folder.isEmpty())
        return false;
    setReport({});   // a refusal from an earlier attempt no longer holds
    const QString target = QFileInfo(folder).absoluteFilePath();
    if (!m_songs->library() || m_songs->folder() != target) {
        if (const QString why = open(target); !why.isEmpty()) {
            setReport(why);
            return false;
        }
    }
    QSettings().setValue(kFolderKey, target);
    qCInfo(lcLocation).noquote() << "library folder:" << target;
    m_missingFolder.clear();
    updateStep();
    return true;
}

QString LibraryLocation::open(const QString &target)
{
    if (m_songs->library() && m_isLive())
        return tr("A service is live. Change the library after the service.");
    if (m_isRestoring())
        return tr("A restore is running. Change the library once it's done.");
    if (visualis::isBackup(target))
        return isBackupReport(target);
    if (const QString held = m_songs->saveHeldEditsReport(); !held.isEmpty())
        return tr("%1 The library wasn't changed.").arg(held);

    const QString previous = m_songs->folder();
    if (m_songs->openLibrary(target))
        return {};
    QString why = tr("The library at %1 couldn't be opened: %2").arg(target, m_songs->error());
    // While a library is missing, only the offered folder can start an empty one, and not while it holds this
    // library. Another Visualis may have the library open, and then its folder must keep its name.
    if (!m_missingFolder.isEmpty() && target == m_offeredFolder
        && m_songs->openError() != visualis::Library::OpenError::InUse)
        why += u' ' + tr("To go on without it, rename that folder in Finder, click Use This Folder again, then start "
                         "an empty library. You can restore a backup into it in Settings > Backup.");
    // Goes back to the library that was open. If none was open, the report says why and no banner
    // repeats it.
    if (previous.isEmpty())
        m_songs->closeLibrary();
    else
        m_songs->openLibrary(previous);
    return why;
}

bool LibraryLocation::useChosen(const QUrl &folder)
{
    const QString chosen = folder.toLocalFile();
    // A backup that's still being made, or that a crash left, has a database but no manifest, and
    // the next backup deletes it.
    if (visualis::inBackupsFolder(chosen)) {
        setReport(isBackupReport(chosen));
        return false;
    }
    // folderFor would put a library inside the backups' folder, which every later backup would
    // read as a backup it can't read.
    if (visualis::holdsBackups(chosen)) {
        setReport(tr("%1 holds backups, not a library. Use a library, then restore a backup into it in "
                     "Settings > Backup.").arg(chosen));
        return false;
    }
    const QString target = folderFor(chosen);
    if (!m_missingFolder.isEmpty() && !holdsLibrary(target)) {
        const QString inside = libraryInside(chosen);
        setReport(inside.isEmpty()
                      ? tr("There's no library in %1. Choose the library's own folder.").arg(chosen)
                      : tr("There's no library in %1, but there's one in %2. If it's the right one, choose that folder.")
                            .arg(chosen, inside));
        return false;
    }
    return use(target);
}

void LibraryLocation::finishSetup()
{
    if (m_step != Step::ChooseDisplays)
        return;
    m_firstRun = false;
    updateStep();
}

QString LibraryLocation::folderFor(const QString &chosen)
{
    // QDir::isEmpty ignores hidden files, such as the .DS_Store that Finder leaves in a folder it showed.
    if (holdsLibrary(chosen) || QDir(chosen).isEmpty())
        return chosen;
    return QDir(chosen).filePath(QStringLiteral("Visualis"));
}

void LibraryLocation::updateStep()
{
    const Step step = !m_missingFolder.isEmpty()           ? Step::LibraryMissing
                      : !m_firstRun                        ? Step::None
                      : m_songs && m_songs->library()      ? Step::ChooseDisplays
                                                           : Step::ChooseLibrary;
    if (step == m_step)
        return;
    m_step = step;
    emit stepChanged();
}

void LibraryLocation::setReport(const QString &report)
{
    if (report == m_report)
        return;
    m_report = report;
    emit reportChanged();
}
