#pragma once

#include "library/syncedfolder.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <functional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// Warns when the open library is in a folder that iCloud Drive or another cloud service syncs (#630). See
// "Synced folder" in GLOSSARY.md. The library stays usable, and Visualis never moves it.
//
// The check can hang on a bad network, so it runs on its own thread, and nothing waits for that thread. When
// another library opens or Visualis quits, Visualis abandons the thread and ignores its answer.
class SyncedFolderWarning : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Says what can go wrong and how to move the library. It's "" while the open library isn't known to be
    // in a synced folder.
    Q_PROPERTY(QString text READ text NOTIFY changed)
    // The same text after a sentence that names the folder, for places that don't show the folder.
    Q_PROPERTY(QString textWithFolder READ textWithFolder NOTIFY changed)
    // Whether to show the warning as a banner. The banner appears in each session until the operator dismisses
    // it for the folder. It moves the panes down, so it isn't shown if something is live when the answer
    // arrives.
    Q_PROPERTY(bool bannerVisible READ bannerVisible NOTIFY changed)

public:
    // Runs on a worker thread.
    using Check = std::function<SyncService(const QString &folder)>;

    explicit SyncedFolderWarning(SongLibrary *songs, QObject *parent = nullptr);
    static SyncedFolderWarning *create(QQmlEngine *qml, QJSEngine *);

    // Only tests use this. It replaces syncServiceOf and checks the open library again.
    void setCheck(Check check);
    // Whether something is live. The app passes serviceLiveCheck. Without a check, nothing counts as live.
    void setLiveCheck(std::function<bool()> isLive) { m_isLive = std::move(isLive); }

    // Hides the banner and never shows it again for this folder on this computer.
    Q_INVOKABLE void dismiss();

    QString text() const;
    QString textWithFolder() const;
    bool bannerVisible() const { return m_bannerVisible; }

signals:
    void changed();

private:
    void followLibrary();
    void startCheck();
    void setService(SyncService service);

    SongLibrary *m_songs;
    Check m_check = [](const QString &folder) { return syncServiceOf(folder); };
    std::function<bool()> m_isLive;
    QString m_folder;   // the open library's, or ""
    quint64 m_generation = 0;   // of the last check started; an answer to an earlier one is dropped
    SyncService m_service = SyncService::None;
    bool m_bannerVisible = false;
};
