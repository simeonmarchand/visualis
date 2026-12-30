#pragma once

#include <QObject>
#include <QString>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// Which folder this computer's library is in (#353). The choice is kept per computer, in the
// app's settings, and SongLibrary opens it.
//
// At launch, a computer that never chose a folder gets the first-run setup. A remembered folder
// stops holding a library when it's renamed or its drive isn't plugged in. Such a folder isn't
// opened, because opening would create an empty library there. The setup asks for the folder instead.
class LibraryLocation : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // What the setup asks for now. It's None once the setup is done, and when it never ran.
    Q_PROPERTY(Step step READ step NOTIFY stepChanged)
    // The folder the setup offers, set before the setup starts. It's a default folder that held a library
    // at launch, if one did. Otherwise the setup offers to create a library there.
    Q_PROPERTY(QString offeredFolder READ offeredFolder NOTIFY stepChanged)
    Q_PROPERTY(bool offeredHoldsLibrary READ offeredHoldsLibrary NOTIFY stepChanged)
    // The remembered folder that holds no library, while `step` is LibraryMissing.
    Q_PROPERTY(QString missingFolder READ missingFolder NOTIFY stepChanged)
    // Why the last choice of folder wasn't used, or "".
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)

public:
    enum class Step {
        None,
        ChooseLibrary,    // first run: no folder was ever chosen on this computer
        LibraryMissing,   // the remembered folder holds no library
        ChooseDisplays,   // first run, with the library open
    };
    Q_ENUM(Step)

    explicit LibraryLocation(SongLibrary *songs, QObject *parent = nullptr);
    // QML's instance refuses a change while a service is live or a restore runs.
    static LibraryLocation *create(QQmlEngine *qml, QJSEngine *);

    // While these return true, a change is refused. The defaults return false. A live service
    // refuses a change only while a library is open: with none open there's no service to lose,
    // as after a crash whose recovered slide shows while the library's folder is missing.
    void setLiveCheck(std::function<bool()> isLive) { m_isLive = std::move(isLive); }
    void setRestoreCheck(std::function<bool()> isRestoring) { m_isRestoring = std::move(isRestoring); }

    // At launch without --library, opens the remembered folder. With none remembered, opens the library
    // in `defaultFolder`, or else the one in `oldDefaultFolder`, and remembers it. A computer from before
    // #353 has its library in the old folder. Otherwise opens nothing, and the setup asks.
    void openAtLaunch(const QString &defaultFolder, const QString &oldDefaultFolder);

    // Opens the library in `folder`, creating it if there's none, and remembers it. On failure
    // the library that was open stays open, nothing is remembered, and `report` says why.
    Q_INVOKABLE bool use(const QString &folder);
    // As use(), for a folder the operator picked. folderFor() says where the library goes.
    Q_INVOKABLE bool useChosen(const QUrl &folder);
    // Ends the setup once the displays are chosen. Settings changes the rest after that. It acts
    // only from ChooseDisplays, so the setup never ends with no library open.
    Q_INVOKABLE void finishSetup();

    // Returns where the library goes when the operator picks `chosen`. That's `chosen` itself when
    // it holds a library or is empty. Otherwise it's a "Visualis" folder inside it, so the
    // library's files don't mix with other files.
    static QString folderFor(const QString &chosen);

    Step step() const { return m_step; }
    QString offeredFolder() const { return m_offeredFolder; }
    bool offeredHoldsLibrary() const { return m_offeredHoldsLibrary; }
    QString missingFolder() const { return m_missingFolder; }
    QString report() const { return m_report; }

signals:
    void stepChanged();
    void reportChanged();

private:
    // Opens `target`, or goes back to the library that was open. Returns why it failed, or "".
    QString open(const QString &target);
    void updateStep();
    void setReport(const QString &report);

    SongLibrary *m_songs;
    std::function<bool()> m_isLive = [] { return false; };
    std::function<bool()> m_isRestoring = [] { return false; };
    QString m_offeredFolder;
    bool m_offeredHoldsLibrary = false;
    bool m_firstRun = false;   // from a first-run launch until finishSetup
    QString m_missingFolder;
    Step m_step = Step::None;
    QString m_report;
};
