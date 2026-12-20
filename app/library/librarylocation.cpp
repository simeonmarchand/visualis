#include "library/librarylocation.h"

#include "library/backup.h"
#include "library/library.h"
#include "library/librarybackup.h"
#include "library/songlibrary.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QSettings>

Q_STATIC_LOGGING_CATEGORY(lcLocation, "visualis.library")

namespace {

const QString kFolderKey = QStringLiteral("library/folder");

bool holdsLibrary(const QString &folder)
{
    return QFileInfo::exists(visualis::Library::databasePath(folder));
}

} // namespace

LibraryLocation::LibraryLocation(SongLibrary *songs, QObject *parent)
    : QObject(parent)
    , m_songs(songs)
{
}

LibraryLocation *LibraryLocation::create(QQmlEngine *qml, QJSEngine *)
{
    auto *location = new LibraryLocation(qml->singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary"));
    location->setLiveCheck(serviceLiveCheck(qml));
    return location;
}

void LibraryLocation::openAtLaunch(const QString &defaultFolder)
{
    m_defaultFolder = defaultFolder;
    m_folder = QSettings().value(kFolderKey).toString();
    if (m_folder.isEmpty() && holdsLibrary(defaultFolder))
        remember(defaultFolder);   // a library from before #353
    if (m_folder.isEmpty()) {
        m_firstRun = true;
        qCInfo(lcLocation) << "no library folder chosen yet: first-run setup";
    } else if (!holdsLibrary(m_folder)) {
        m_missingFolder = m_folder;
        qCWarning(lcLocation).noquote() << "no library in" << m_folder << "- not opened, asking for its folder";
    } else {
        m_songs->openLibrary(m_folder);
    }
    emit folderChanged();
    emit setupChanged();
}

bool LibraryLocation::use(const QString &folder)
{
    if (folder.isEmpty())
        return false;
    const QString target = QFileInfo(folder).absoluteFilePath();
    if (m_songs->library() && m_songs->folder() == target) {
        remember(target);
        setReport({});
        return true;
    }
    if (m_isLive()) {
        setReport(tr("A service is live. Change the library after the service."));
        return false;
    }
    if (visualis::isBackup(target)) {
        setReport(tr("%1 is a backup, not a library. Use a library, then restore the backup into it in "
                     "Settings > Backup.").arg(target));
        return false;
    }
    if (const QStringList held = m_songs->saveHeldEdits(); !held.isEmpty()) {
        QStringList titles;
        for (const QString &t : held)
            titles << u'"' + t + u'"';
        setReport(tr("Another program is using the library, so edits to %1 aren't saved yet. The library wasn't "
                     "changed.").arg(QLocale().createSeparatedList(titles)));
        return false;
    }

    const QString previous = m_songs->folder();
    if (!m_songs->openLibrary(target)) {
        const QString why = tr("The library at %1 couldn't be opened: %2").arg(target, m_songs->error());
        // Back to the library that was open. With none, the report here says why, not a banner too.
        if (previous.isEmpty())
            m_songs->closeLibrary();
        else
            m_songs->openLibrary(previous);
        setReport(why);
        return false;
    }
    remember(target);
    setReport({});
    if (!m_missingFolder.isEmpty()) {
        m_missingFolder.clear();
        emit setupChanged();
    }
    return true;
}

bool LibraryLocation::useChosen(const QUrl &folder)
{
    return use(folderFor(folder.toLocalFile()));
}

void LibraryLocation::finishSetup()
{
    if (!m_firstRun)
        return;
    m_firstRun = false;
    emit setupChanged();
}

QString LibraryLocation::folderFor(const QString &chosen)
{
    // Hidden files such as Finder's .DS_Store don't count.
    if (holdsLibrary(chosen) || QDir(chosen).isEmpty())
        return chosen;
    return QDir(chosen).filePath(QStringLiteral("Visualis"));
}

void LibraryLocation::remember(const QString &folder)
{
    QSettings().setValue(kFolderKey, folder);
    if (folder == m_folder)
        return;
    m_folder = folder;
    qCInfo(lcLocation).noquote() << "library folder:" << folder;
    emit folderChanged();
}

void LibraryLocation::setReport(const QString &report)
{
    if (report == m_report)
        return;
    m_report = report;
    emit reportChanged();
}
