#pragma once

#include "library/backup.h"

#include <QDateTime>
#include <QObject>
#include <QString>
#include <QtQml/qqmlregistration.h>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class LibraryBackup;
class QJSEngine;
class QQmlEngine;
class SongLibrary;

// Restores the open library from a backup in the backup folder (#351), from the Backup pane of
// Settings. inspect() reads the backup and sets `confirmation`. restore() then replaces the
// library in two steps on worker threads:
//   1. Staging, with the library open, runs stageRestore.
//   2. Finishing, with the library closed, runs finishRestore. It backs the library up as it
//      is, so the restore can be undone, then swaps the staged database in. The library opens
//      again afterward.
// Nothing starts while a service is live or a backup runs. Backups are held until the restore
// ends. A service that goes live during step 1 stops the restore before the library is closed.
class LibraryRestore : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // True from inspect() or restore() until the work on the worker thread ends.
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    // Whether inspect() would start. It needs a library and a backup folder, with no backup or
    // restore running. inspect() and restore() also refuse while a service is live.
    Q_PROPERTY(bool canRestore READ canRestore NOTIFY canRestoreChanged)
    // What the restore is doing, for the operator, while it runs.
    Q_PROPERTY(QString status READ status NOTIFY runningChanged)
    // What restoring the inspected backup replaces, for the operator to confirm. It is empty
    // when no backup waits for confirmation.
    Q_PROPERTY(QString confirmation READ confirmation NOTIFY confirmationChanged)
    // The outcome of the last inspect() or restore(), and whether it failed.
    Q_PROPERTY(QString report READ report NOTIFY reportChanged)
    Q_PROPERTY(bool failed READ failed NOTIFY reportChanged)

public:
    LibraryRestore(SongLibrary *songs, LibraryBackup *backup, QObject *parent = nullptr);
    ~LibraryRestore() override;
    // Restores wait while LiveState and the outputs show a live service.
    static LibraryRestore *create(QQmlEngine *qml, QJSEngine *);

    // Nothing starts while this returns true. The default returns false.
    void setLiveCheck(std::function<bool()> isLive) { m_isLive = std::move(isLive); }
    // Reads the backup in folder `backup`, a path from LibraryBackup::backups, on the worker
    // thread. Then sets `confirmation`, or sets `report` if the backup can't be restored.
    // Returns false when it can't start.
    Q_INVOKABLE bool inspect(const QString &backup);
    // Restores the inspected backup. Returns false when nothing waits for confirmation. Also
    // returns false when a service is live or a backup started meanwhile, and sets `report` to
    // say why.
    Q_INVOKABLE bool restore();
    // Forgets the inspected backup.
    Q_INVOKABLE void cancel();
    // Forgets the inspected backup because the operator wasn't there to be asked, and sets `report` to
    // say so (#614).
    Q_INVOKABLE void cancelUnasked();

    bool running() const { return m_step != Step::Idle; }
    bool canRestore() const;
    QString status() const;
    QString confirmation() const;
    QString report() const { return m_report; }
    bool failed() const { return m_failed; }

signals:
    void runningChanged();
    void canRestoreChanged();
    void confirmationChanged();
    void reportChanged();

private:
    enum class Step { Idle, Inspecting, Staging, Finishing };
    // A backup that inspect() read, waiting for the operator to confirm.
    struct Pending {
        QString path;
        visualis::BackupSummary summary;
        bool thisLibrary = false;
        visualis::LibraryCounts now;   // the open library's, when the backup was read
        bool unopenable = false;       // replacing a library that couldn't be opened (#536)
        QString targetFolder;
    };
    // What restore() passes from one step to the next.
    struct Restoring {
        QString libraryFolder;
        QDateTime created;   // the backup's
        bool unopenable = false;
    };

    bool isUnopenableRecoverable() const;
    QString targetFolder() const;
    // Moves to `step` and runs `work` on a new thread, then hands its result to `done` on this
    // thread. `done` starts the next step or calls end(). `work` must use only its captures,
    // because the thread may outlive this object at quit.
    template <typename Result>
    void onWorker(Step step, std::function<Result()> work, std::function<void(Result)> done);
    bool serviceLive() const { return m_isLive && m_isLive(); }
    void staged(const Restoring &restoring, const visualis::RestoreResult &result);
    void finished(const Restoring &restoring, const visualis::RestoreResult &staged, const visualis::FinishResult &result,
                  const QDateTime &replaced);
    // Returns to Idle and sets the outcome for the operator.
    void end(const QString &report, bool failed);
    void setPending(std::optional<Pending> pending);

    SongLibrary *m_songs;
    LibraryBackup *m_backup;
    std::function<bool()> m_isLive;
    Step m_step = Step::Idle;
    bool m_restoringUnopenable = false;
    std::optional<Pending> m_pending;
    QString m_report;
    bool m_failed = false;
    std::shared_ptr<std::atomic_bool> m_stop = std::make_shared<std::atomic_bool>(false);
};
