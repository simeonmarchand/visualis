#include "background/backgroundsequence.h"
#include "library/heldtyping.h"
#include "library/librarylocation.h"
#include "library/mediadownload.h"
#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "library/syncedfolderwarning.h"
#include "live/applog.h"
#include "live/commandsqml.h"
#include "live/livestate.h"
#include "live/recovery.h"
#include "live/slidetimer.h"
#include "live/songusagerecorder.h"
#include "midi/midiinputs.h"
#include "output/airquestions.h"
#include "output/outputcontroller.h"
#include "output/testpattern.h"
#include "pco/planimporter.h"
#include "pco/planningcenter.h"

#include <QCommandLineParser>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QScreen>
#include <QSettings>
#include <QTranslator>
#include <QtQml/qqmlextensionplugin.h>

#include <optional>

Q_IMPORT_QML_PLUGIN(Visualis_UiPlugin)

#ifdef Q_OS_MACOS
// Qt names the app menu's Preferences-role item "Preferences..." whatever the QML says; macOS 13
// and later call it Settings…. Qt looks the name up through translate(), so answer it there.
class AppMenuNames : public QTranslator
{
public:
    using QTranslator::QTranslator;
    QString translate(const char *context, const char *source, const char *, int) const override
    {
        if (qstrcmp(context, "MAC_APPLICATION_MENU") == 0 && qstrcmp(source, "Preferences...") == 0)
            return QStringLiteral("Settings…");
        return {};
    }
    bool isEmpty() const override { return false; }
};
#endif

int main(int argc, char *argv[])
{
#ifdef Q_OS_MACOS
    // AVFoundation, not Qt's default FFmpeg backend: it paced ProRes cleanly where FFmpeg
    // didn't, and uses Apple's hardware decoders (ADR 0001). Must be set before Qt Multimedia starts.
    if (!qEnvironmentVariableIsSet("QT_MEDIA_BACKEND"))
        qputenv("QT_MEDIA_BACKEND", "darwin");
#endif
    // Deterministic custom-control styling across macOS, Linux, and Windows.
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName("Visualis");
    QCoreApplication::setApplicationName("Visualis");
    QCoreApplication::setApplicationVersion(VISUALIS_VERSION);   // shown in About
#ifdef Q_OS_MACOS
    AppMenuNames appMenuNames;
    QCoreApplication::installTranslator(&appMenuNames);
#endif

    // Test options, used by scripts/hotplug-test.sh, scripts/crash-test.sh, and soak runs.
    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption settingsDirOpt("settings-dir",
        "Keep settings in an INI file in this directory instead of the user's preferences.", "dir");
    const QCommandLineOption assignOpt("assign",
        "Put an output on the display with this name, e.g. stage=\"Fake Stage\". Repeatable.", "role=name");
    const QCommandLineOption libraryOpt("library",
        "Use the library in this folder instead of the one this computer chose, and skip the first-run setup.", "dir");
    const QCommandLineOption journalOpt("journal",
        "Keep the crash-recovery journal in this file instead of Application Support.", "file");
    const QCommandLineOption logOpt("log",
        "Write the rotating app log to this file instead of the default log folder.", "file");
    const QCommandLineOption commandOpt("command",
        "Run an operator command after startup, e.g. next_slide or goto_slide=2. Repeatable.", "name[=arg]");
    const QCommandLineOption importOpt("import",
        "Import the Visualis song and service exports in this folder, and open the last service.", "dir");
    const QCommandLineOption quitOpt("quit-without-asking",
        "Quit when asked to, even while an output shows something live.");
    parser.addOptions({settingsDirOpt, assignOpt, libraryOpt, journalOpt, logOpt, commandOpt, importOpt, quitOpt});
    parser.process(app);

    AppLog::SessionGuard appLogGuard;
    const QString logPath = parser.isSet(logOpt) ? parser.value(logOpt) : AppLog::defaultLogPath();
    if (AppLog::startSession(logPath))
        qInfo().noquote() << "Visualis" << VISUALIS_VERSION << "started; log:" << logPath;
    else
        qWarning().noquote() << "couldn't open rotating log file:" << logPath;

    if (parser.isSet(settingsDirOpt)) {
        // Before anything creates a QSettings.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, parser.value(settingsDirOpt));
    }

    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Visualis.Ui", "Main");

    // After the window is up, so a library that can't be opened shows its error there.
    auto *songs = engine.singletonInstance<SongLibrary *>("Visualis.Ui", "SongLibrary");
    auto *services = engine.singletonInstance<ServiceList *>("Visualis.Ui", "ServiceList");
    // Readings are split for the audience's shape (#509). Set before the library opens and
    // resumeLive, so a recovered reading is split as it was on screen.
    auto *outputs = engine.singletonInstance<OutputController *>("Visualis.Ui", "OutputController");
    if (services && outputs) {
        services->setAudienceAspect(outputs->audienceAspect());
        QObject::connect(outputs, &OutputController::placementChanged, services,
                         [services, outputs] { services->setAudienceAspect(outputs->audienceAspect()); });
    }
    if (parser.isSet(libraryOpt)) {
        if (songs)
            songs->openLibrary(parser.value(libraryOpt));
    } else if (auto *location = engine.singletonInstance<LibraryLocation *>("Visualis.Ui", "LibraryLocation")) {
        // Or the first-run setup asks (#353).
        location->openAtLaunch(SongLibrary::defaultFolder(), SongLibrary::oldDefaultFolder());
    }
    if (parser.isSet(importOpt) && songs && services) {
        const QUrl folder = QUrl::fromLocalFile(QFileInfo(parser.value(importOpt)).absoluteFilePath());
        // Songs first, so the services' songs are there. The import runs on a worker; wait
        // for it (the window keeps running) so --command below sees the imported service.
        QEventLoop wait;
        QObject::connect(songs, &SongLibrary::importFinished, &wait, &QEventLoop::quit);
        if (songs->importSongs(folder))
            wait.exec();
        services->importServices(folder);
    }

    if (auto *importer = engine.singletonInstance<PlanImporter *>("Visualis.Ui", "PlanImporter")) {
        importer->setPlanningCenter(engine.singletonInstance<PlanningCenter *>("Visualis.Ui", "PlanningCenter"));
        importer->setSongLibrary(songs);
        if (services) {
            QObject::connect(importer, &PlanImporter::imported, services,
                             [services](const QString &id) { services->openAdded(id); });
            // Reloaded from the library, so the list's next edit doesn't save over the merge.
            QObject::connect(importer, &PlanImporter::reimported, services, &ServiceList::serviceReimported);
        }
    }

    // Back to what was live if the last run crashed (#25), then journal every change.
    auto *live = engine.singletonInstance<visualis::LiveState *>("Visualis.Ui", "LiveState");
    const QString journal = parser.isSet(journalOpt) ? parser.value(journalOpt) : Recovery::defaultJournalPath();
    if (auto *recovery = engine.singletonInstance<Recovery *>("Visualis.Ui", "Recovery"); recovery && live) {
        if (recovery->start(journal, live)) {
            if (services)
                services->resumeLive();   // without changing the viewed service (#163)
            if (songs && live->itemId().isNull() && !live->songId().isEmpty())
                songs->select(live->songId());
        }
    }
    // Restores the typing that Reflow held when the last run crashed (#581).
    if (auto *typing = engine.singletonInstance<HeldTyping *>("Visualis.Ui", "HeldTyping"))
        typing->start(HeldTyping::pathBeside(journal));

    if (outputs) {
        for (const QString &a : parser.values(assignOpt)) {
            const QString role = a.section('=', 0, 0);
            const QString name = a.section('=', 1);
            bool found = false;
            for (const QVariant &d : outputs->displays()) {
                if (d.toMap().value("label").toString().startsWith(name + " (")) {
                    outputs->assign(role, d.toMap().value("ref").toString());
                    found = true;
                }
            }
            if (!found)
                qCWarning(lcOutput).noquote() << "--assign: no display named" << name;
        }
    }
    // Moves the background through its media playlist (#574), whether or not any QML shows it.
    engine.singletonInstance<BackgroundSequence *>("Visualis.Ui", "BackgroundSequence");
    // Moves an item with a slide timer through its slides (#377), the same way.
    engine.singletonInstance<SlideTimer *>("Visualis.Ui", "SlideTimer");
    // Downloads the library's media that iCloud removed from this Mac (#620), the same way.
    engine.singletonInstance<MediaDownload *>("Visualis.Ui", "MediaDownload");
    // Warns when the library is in a folder that iCloud or another cloud service syncs (#630).
    if (auto *synced = engine.singletonInstance<SyncedFolderWarning *>("Visualis.Ui", "SyncedFolderWarning"))
        synced->setCheck([](const QString &folder) { return syncServiceOf(folder); });
    // Records the songs shown, for the song usage report (#378).
    std::optional<SongUsageRecorder> usage;
    auto *pattern = engine.singletonInstance<TestPattern *>("Visualis.Ui", "TestPattern");
    if (songs && live && outputs && pattern) {
        usage.emplace(songs, live);
        usage->followOutputs(outputs, pattern);
    }

    if (parser.isSet(quitOpt)) {
        if (auto *questions = engine.singletonInstance<AirQuestions *>("Visualis.Ui", "AirQuestions"))
            questions->quitAnyway();
    }

    // MIDI cues (#380) work from launch, without opening Settings. Starting returns at once;
    // CoreMIDI starts up on its own thread.
    if (auto *midi = engine.singletonInstance<MidiInputs *>("Visualis.Ui", "MidiInputs"))
        midi->start();
    if (auto *commands = engine.singletonInstance<Commands *>("Visualis.Ui", "Commands")) {
        for (const QString &c : parser.values(commandOpt)) {
            const QString name = c.section('=', 0, 0);
            const QVariant arg = c.contains('=') ? QVariant(c.section('=', 1)) : QVariant();
            if (name == "goto_item" && services && live && live->serviceId().isNull()) {
                bool ok = false;
                if (const int item = arg.toInt(&ok); ok)
                    services->goLive(item, 0);
            } else {
                commands->run(name, arg);
            }
        }
    }
    return app.exec();
}
