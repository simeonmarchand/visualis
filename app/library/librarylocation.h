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
// that no longer holds a library (renamed, or on a drive that isn't plugged in) isn't opened,
// because opening would create an empty library there. The setup asks for the folder instead.
class LibraryLocation : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // The folder this computer uses, or "" before one is chosen.
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged)
    // Where the first-run setup offers to create the library.
    Q_PROPERTY(QString defaultFolder READ defaultFolder NOTIFY setupChanged)
    // The first-run setup is showing: no folder was ever chosen on this computer.
    Q_PROPERTY(bool firstRun READ firstRun NOTIFY setupChanged)
    // The remembered folder, when it holds no library at launch; else "".
    Q_PROPERTY(QString missingFolder READ missingFolder NOTIFY setupChanged)
    // Why the last choice of folder wasn't used, or "".
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)

public:
    explicit LibraryLocation(SongLibrary *songs, QObject *parent = nullptr);
    // QML's instance waits while a service is live, as a restore does.
    static LibraryLocation *create(QQmlEngine *qml, QJSEngine *);

    // Nothing changes while this returns true. The default returns false.
    void setLiveCheck(std::function<bool()> isLive) { m_isLive = std::move(isLive); }

    // At launch, without --library: opens the remembered folder. With none remembered, opens
    // `defaultFolder` if it holds a library (a computer from before #353) and remembers it.
    // Otherwise opens nothing, and the setup asks.
    void openAtLaunch(const QString &defaultFolder);

    // Opens the library in `folder`, creating it if there's none, and remembers it. On failure
    // the library that was open stays open, nothing is remembered, and `report` says why.
    Q_INVOKABLE bool use(const QString &folder);
    // As use(), for a folder the operator picked: see folderFor().
    Q_INVOKABLE bool useChosen(const QUrl &folder);
    // The setup is done; Settings changes the rest.
    Q_INVOKABLE void finishSetup();

    // Where the library goes when the operator picks `chosen`: `chosen` itself when it holds a
    // library or is empty, else a "Visualis" folder inside it, so a library doesn't scatter its
    // files among others.
    static QString folderFor(const QString &chosen);

    QString folder() const { return m_folder; }
    QString defaultFolder() const { return m_defaultFolder; }
    bool firstRun() const { return m_firstRun; }
    QString missingFolder() const { return m_missingFolder; }
    QString report() const { return m_report; }

signals:
    void folderChanged();
    void setupChanged();
    void reportChanged();

private:
    void remember(const QString &folder);
    void setReport(const QString &report);

    SongLibrary *m_songs;
    std::function<bool()> m_isLive = [] { return false; };
    QString m_folder;
    QString m_defaultFolder;
    bool m_firstRun = false;
    QString m_missingFolder;
    QString m_report;
};
