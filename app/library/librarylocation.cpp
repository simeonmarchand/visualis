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
    const std::function<bool()> live = serviceLiveCheck(qml);
    // A restore closes the library for its last step and then opens it again, so a folder chosen
    // meanwhile would be remembered while the old library stayed open.
    QPointer<LibraryRestore> restore = qml->singletonInstance<LibraryRestore *>("Visualis.Ui", "LibraryRestore");
    location->setBusyCheck([live, restore] {
        if (live())
            return tr("A service is live. Change the library after the service.");
        if (restore && restore->running())
            return tr("A restore is running. Change the library once it's done.");
        return QString();
    });
    return location;
}

void LibraryLocation::openAtLaunch(const QString &defaultFolder)
{
    if (!m_songs)
        return;
    m_defaultFolder = defaultFolder;
    QString folder = QSettings().value(kFolderKey).toString();
    if (folder.isEmpty() && holdsLibrary(defaultFolder)) {
        folder = defaultFolder;   // a library from before #353
        QSettings().setValue(kFolderKey, folder);
        qCInfo(lcLocation).noquote() << "library folder:" << folder;
    }
    if (folder.isEmpty()) {
        m_firstRun = true;
        qCInfo(lcLocation) << "no library folder chosen yet: first-run setup";
    } else if (!holdsLibrary(folder)) {
        m_missingFolder = folder;
        qCWarning(lcLocation).noquote() << "no library in" << folder << "- not opened, asking for its folder";
    } else {
        m_songs->openLibrary(folder);
    }
    updateStep();
    emit stepChanged();   // the default folder, even when the step stays None
}

bool LibraryLocation::use(const QString &folder)
{
    if (!m_songs || folder.isEmpty())
        return false;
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
    setReport({});
    updateStep();
    return true;
}

QString LibraryLocation::open(const QString &target)
{
    if (const QString busy = m_busy(); !busy.isEmpty())
        return busy;
    if (visualis::isBackup(target))
        return tr("%1 is a backup, not a library. Use a library, then restore the backup into it in "
                  "Settings > Backup.").arg(target);
    if (const QString held = m_songs->saveHeldEditsReport(); !held.isEmpty())
        return tr("%1 The library wasn't changed.").arg(held);

    const QString previous = m_songs->folder();
    if (m_songs->openLibrary(target))
        return {};
    const QString why = tr("The library at %1 couldn't be opened: %2").arg(target, m_songs->error());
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
    return use(folderFor(folder.toLocalFile()));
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
