#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <functional>
#include <memory>
#include <optional>

class QJSEngine;
class QQmlEngine;
class SongLibrary;

// Backs up the open library to a folder the church chooses (#350, plan 5.9), when the operator
// asks (File > Back Up Library Now, or Settings) or on a schedule. backup.h has what a backup
// holds. A backup runs on a worker thread whose disk reads yield to the outputs' video, so it
// never holds up the operator window or a service. The folder, schedule and number kept are in
// QSettings: they belong to this Mac and its drives, not to the library.
class LibraryBackup : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Absolute; empty until one is chosen.
    Q_PROPERTY(QString folder READ folder NOTIFY settingsChanged)
    // "off", "daily" or "weekly".
    Q_PROPERTY(QString schedule READ schedule WRITE setSchedule NOTIFY settingsChanged)
    // How many backups to keep; the oldest go after each new one.
    Q_PROPERTY(int keep READ keep WRITE setKeep NOTIFY settingsChanged)
    Q_PROPERTY(int maxKeep READ maxKeep CONSTANT)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    // Whether backUpNow would start: a folder is chosen, a library is open, none is running.
    Q_PROPERTY(bool canBackUp READ canBackUp NOTIFY canBackUpChanged)
    // The newest backup's time in the folder, for the operator; empty when there's none.
    Q_PROPERTY(QString lastBackup READ lastBackup NOTIFY reportChanged)
    // The last backup's outcome in a line, and whether it failed.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY reportChanged)

public:
    static constexpr int kDefaultKeep = 10;
    static constexpr int kMaxKeep = 100;

    explicit LibraryBackup(SongLibrary *songs, QObject *parent = nullptr);
    ~LibraryBackup() override;
    // Waits while a service is live, from LiveState and the outputs.
    static LibraryBackup *create(QQmlEngine *qml, QJSEngine *);

    // Makes `folder` the backup folder. Returns false when it isn't a folder.
    Q_INVOKABLE bool setFolder(const QUrl &folder);
    void setSchedule(const QString &schedule);
    void setKeep(int keep);
    // Starts a backup now. Returns false and starts nothing unless canBackUp.
    Q_INVOKABLE bool backUpNow();
    // Starts a backup if the schedule says one is due and no service is live; called every few
    // minutes. Returns whether it started a check: the worker decides whether one is due, as
    // reading the folder can be slow on a network drive.
    bool checkSchedule();
    // Scheduled backups wait while this returns true. By default nothing is live.
    void setLiveCheck(std::function<bool()> isLive) { m_isLive = std::move(isLive); }

    QString folder() const { return m_folder; }
    QString schedule() const { return m_schedule; }
    int keep() const { return m_keep; }
    static int maxKeep() { return kMaxKeep; }
    bool running() const;
    bool canBackUp() const;
    QString lastBackup() const { return m_lastBackup; }
    QString report() const { return m_report; }
    bool failed() const { return m_failed; }

signals:
    void settingsChanged();
    void runningChanged();
    void canBackUpChanged();
    void reportChanged();

private:
    struct Run;
    enum class Mode { Now, IfDue, StatusOnly };
    bool start(Mode mode);
    void finish();

    SongLibrary *m_songs;
    QString m_folder;
    QString m_schedule;
    int m_keep = kDefaultKeep;
    std::function<bool()> m_isLive;
    std::unique_ptr<Run> m_run;
    // A backup asked for while the newest backup's time was being read; it starts next.
    std::optional<Mode> m_queued;
    QTimer m_timer;
    QString m_lastBackup;
    QString m_report;
    bool m_failed = false;
};
