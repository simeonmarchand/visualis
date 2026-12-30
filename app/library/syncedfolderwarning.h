#pragma once

#include "library/syncedfolder.h"

#include <QDeadlineTimer>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include <chrono>
#include <functional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;
template <typename T> class QFutureWatcher;

// Warns when the open library is in a folder that iCloud Drive or another cloud service syncs (#630). See
// "Synced folder" in GLOSSARY.md. It only warns: the library stays usable, and Visualis never moves it.
//
// Finding out can hang while the network is bad, so it runs on its own thread, and nothing waits for that
// thread. When another library opens or Visualis quits, the thread is abandoned and its answer is dropped.
class SyncedFolderWarning : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // What can go wrong and how to move the library, or "" while the open library isn't known to be in a
    // synced folder.
    Q_PROPERTY(QString text READ text NOTIFY changed)
    // Whether to show `text` as a banner. The banner comes up for each such folder until it's dismissed.
    Q_PROPERTY(bool bannerVisible READ bannerVisible NOTIFY changed)

public:
    // Runs on a worker thread.
    using Check = std::function<SyncService(const QString &folder)>;
    struct Timing {
        // The banner moves the panes down, so it waits while something is live. It then waits until nothing
        // has been live for `quiet`, because the screen can also be clear for a moment in a service.
        std::chrono::milliseconds quiet = std::chrono::minutes(5);
        std::chrono::milliseconds liveCheck = std::chrono::seconds(1);   // while the banner waits
    };

    explicit SyncedFolderWarning(SongLibrary *songs, QObject *parent = nullptr);
    static SyncedFolderWarning *create(QQmlEngine *qml, QJSEngine *);

    // The app passes syncServiceOf. Without a check, as in most tests, no folder counts as synced.
    void setCheck(Check check);
    // Whether something is live. The app passes serviceLiveCheck. Without a check, nothing counts as live.
    void setLiveCheck(std::function<bool()> isLive) { m_isLive = std::move(isLive); }
    void setTiming(const Timing &timing) { m_timing = timing; }   // for tests

    // Hides the banner, and doesn't show it for this folder again on this computer.
    Q_INVOKABLE void dismiss();

    QString text() const { return m_text; }
    bool bannerVisible() const { return m_bannerVisible; }

signals:
    void changed();

private:
    void followLibrary();
    void startCheck();
    void setService(SyncService service);
    void showBannerUnlessLive();

    SongLibrary *m_songs;
    Check m_check;
    std::function<bool()> m_isLive;
    Timing m_timing;
    QString m_folder;   // the open library's, or ""
    QFutureWatcher<SyncService> *m_answer = nullptr;   // while a check runs
    QTimer m_liveCheck;
    QDeadlineTimer m_quiet;   // expired once nothing has been live for long enough
    QString m_text;
    bool m_bannerVisible = false;
};
