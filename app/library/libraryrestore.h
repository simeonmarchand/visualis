#pragma once

#include "library/backup.h"

#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <functional>
#include <memory>

class LibraryBackup;
class QJSEngine;
class QQmlEngine;
class SongLibrary;

// Restores the open library from a backup in the backup folder (#351), from the Backup pane of
// Settings. inspect() reads the backup and sets `confirmation`; restore() then replaces the
// library:
//   1. stages the backup's database and media beside the open library (stageRestore);
//   2. closes the library and backs it up as it is, so the restore can be undone;
//   3. swaps the staged database in (finishRestore) and opens the library again.
// Nothing starts while a service is live or a backup runs, and backups are held until it ends.
// A service that goes live during step 1 stops the restore before the library is closed.
class LibraryRestore : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // True from inspect() or restore() until the work on the worker thread ends.
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    // Whether inspect() would start: a library and a backup folder, and no backup or restore
    // running. inspect() and restore() also refuse while a service is live.
    Q_PROPERTY(bool canRestore READ canRestore NOTIFY canRestoreChanged)
    // What the restore is doing, for the operator, while it runs.
    Q_PROPERTY(QString status READ status NOTIFY runningChanged)
    // What restoring the inspected backup replaces, for the operator to confirm; empty when no
    // backup waits for confirmation.
    Q_PROPERTY(QString confirmation READ confirmation NOTIFY confirmationChanged)
    // The outcome of the last inspect() or restore(), and whether it failed.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY reportChanged)

public:
    LibraryRestore(SongLibrary *songs, LibraryBackup *backup, QObject *parent = nullptr);
    ~LibraryRestore() override;
    static LibraryRestore *create(QQmlEngine *qml, QJSEngine *);

    // Reads the backup in folder `backup` (a LibraryBackup::backups path) on the worker thread,
    // then sets `confirmation`, or `report` if it can't be restored. Returns false when it
    // can't start.
    Q_INVOKABLE bool inspect(const QString &backup);
    // Restores the inspected backup. Returns false, with `report` saying why, when nothing
    // waits for confirmation or a service is live.
    Q_INVOKABLE bool restore();
    // Forgets the inspected backup.
    Q_INVOKABLE void cancel();

    bool running() const { return !m_status.isEmpty(); }
    bool canRestore() const;
    QString status() const { return m_status; }
    QString confirmation() const { return m_confirmation; }
    QString report() const { return m_report; }
    bool failed() const { return m_failed; }

signals:
    void runningChanged();
    void canRestoreChanged();
    void confirmationChanged();
    void reportChanged();

private:
    // Runs `work` on a new thread and hands its result to `done` on this thread. `work` must
    // use only its captures: the thread may outlive this object at quit.
    template <typename Result>
    void onWorker(const QString &status, std::function<Result()> work, std::function<void(Result)> done);
    void staged(const visualis::RestoreResult &result);
    void swapped(const visualis::BackupResult &before, const QString &error);
    void end(const QString &report, bool failed);
    void setConfirmation(const QString &confirmation);

    SongLibrary *m_songs;
    LibraryBackup *m_backup;
    QString m_status;
    QString m_backupPath;   // the inspected backup
    visualis::BackupSummary m_summary;
    QString m_confirmation;
    QString m_libraryFolder;   // while restoring
    visualis::RestoreResult m_staged;
    QString m_report;
    bool m_failed = false;
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
};
