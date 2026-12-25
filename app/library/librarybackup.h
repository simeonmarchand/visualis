#pragma once

#include "library/backup.h"

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>

class OutputController;
class QJSEngine;
class QQmlEngine;
class SongLibrary;

namespace visualis {
class LiveState;
}

// Whether a service is live. A service is live when an output is showing a slide, a background or a
// prop (#376). Scheduled backups and restores wait while one is.
bool serviceIsLive(const visualis::LiveState &live, const OutputController &outputs);
// The same for the app's own live state and outputs.
std::function<bool()> serviceLiveCheck(QQmlEngine *qml);
// A backup's time as the operator sees it, in local time and short format.
QString backupTime(const QDateTime &created);

// Backs up the open library to a folder the church chooses (#350, plan 5.9). A backup runs on a
// schedule, or when the operator asks for one from File > Back Up Library Now or from Settings.
// backup.h describes what a backup contains. The work runs on a worker thread whose disk reads
// yield to the outputs' video, so it never delays the operator window or a service. QSettings
// stores the folder, the schedule and the number of backups kept, because they belong to this
// Mac and its drives, not to the library.
class LibraryBackup : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // An absolute path, or empty until the operator chooses a folder.
    Q_PROPERTY(QString folder READ folder NOTIFY settingsChanged)
    // One of "off", "daily" or "weekly".
    Q_PROPERTY(QString schedule READ schedule WRITE setSchedule NOTIFY settingsChanged)
    // How many backups to keep. Each new backup removes the oldest ones beyond this number.
    Q_PROPERTY(int keep READ keep WRITE setKeep NOTIFY settingsChanged)
    Q_PROPERTY(int maxKeep READ maxKeep CONSTANT)
    // True while a backup runs or waits for the folder read to finish.
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    // Whether backUpNow would start. It needs a chosen folder and an open library, and no backup
    // can be running.
    Q_PROPERTY(bool canBackUp READ canBackUp NOTIFY canBackUpChanged)
    // The time of the newest backup in the folder, shown to the operator. Empty when the folder
    // has no backup.
    Q_PROPERTY(QString lastBackup READ lastBackup NOTIFY reportChanged)
    // Every backup in the folder, of any library, newest first, for a restore (#351):
    // {path, created, thisLibrary, beforeRestore}. `created` is in local time, for the operator.
    Q_PROPERTY(QVariantList backups READ backups NOTIFY reportChanged)
    // A one-line summary of the last backup's outcome, and whether it failed.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY reportChanged)

public:
    static constexpr int kDefaultKeep = 10;
    static constexpr int kMaxKeep = 100;

    // Reads the folder immediately and backs up if a scheduled backup is due.
    explicit LibraryBackup(SongLibrary *songs, QObject *parent = nullptr);
    ~LibraryBackup() override;
    // Scheduled backups wait while LiveState and the outputs show a live service.
    static LibraryBackup *create(QQmlEngine *qml, QJSEngine *);

    // Sets `folder` as the backup folder and reads it. Returns false when the path isn't a folder.
    Q_INVOKABLE bool setFolder(const QUrl &folder);
    void setSchedule(const QString &schedule);
    void setKeep(int keep);
    // Starts a backup now, or after the current folder read if one is running. Returns false and
    // starts nothing unless canBackUp is true.
    Q_INVOKABLE bool backUpNow();
    // Reads the newest backup's time from the folder, then backs up if a scheduled backup is due
    // and no service is live. The worker thread does the read, because a network drive can be
    // slow. A timer calls this every 15 minutes. Returns false when a read or a backup is already
    // running.
    bool checkSchedule();
    // Scheduled backups wait while this returns true. The default returns false.
    void setLiveCheck(std::function<bool()> isLive) { m_isLive = std::move(isLive); }
    // While held, no backup or folder read starts. A restore holds backups while it reads the
    // backup folder and replaces the library. Releasing the hold checks the schedule at once.
    void setHeld(bool held);

    QString folder() const { return m_folder; }
    QString schedule() const;
    int keep() const { return m_keep; }
    static int maxKeep() { return kMaxKeep; }
    bool running() const;
    // True while the worker reads the folder.
    bool checking() const;
    bool canBackUp() const;
    QString lastBackup() const { return m_lastBackup; }
    QVariantList backups() const { return m_backups; }
    QString report() const { return m_report; }
    bool failed() const { return m_failed; }

signals:
    void settingsChanged();
    void runningChanged();
    void canBackUpChanged();
    void reportChanged();

private:
    struct Run;
    // Starts a folder read or a backup. Returns false when one is already running or neither can
    // run.
    bool start(bool backUp);
    void finish();
    void setReport(const QString &report, bool failed);
    // Reports why scheduled backups can't run, once and not at every check. "" takes the report back.
    void reportSchedule(const QString &problem);

    SongLibrary *m_songs;
    QString m_folder;
    visualis::BackupSchedule m_schedule = visualis::BackupSchedule::Off;
    int m_keep = kDefaultKeep;
    std::function<bool()> m_isLive;
    std::unique_ptr<Run> m_run;
    bool m_backUpAfterRead = false;   // Back Up Now pressed while the folder was being read
    bool m_held = false;
    QTimer m_timer;
    QString m_lastBackup;
    QVariantList m_backups;
    QString m_report;
    bool m_failed = false;
    QString m_scheduleProblem;
};
