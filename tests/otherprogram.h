#pragma once

#include "library/library.h"

#include <QDir>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTest>
#include <QUuid>

// Another program (sqlite3, a backup tool) with its own connection to a library's database.
// The library lock (#109) keeps out other Visualis processes, not these, so code that copes
// with a database someone else has locked is tested against one of these.
class OtherProgram
{
public:
    explicit OtherProgram(const QString &libraryFolder)
        : m_name(QStringLiteral("other-program-") + QUuid::createUuid().toString(QUuid::WithoutBraces))
    {
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", m_name);
        db.setDatabaseName(QDir(libraryFolder).filePath("library.sqlite"));
        db.open();
    }
    ~OtherProgram()
    {
        QSqlDatabase::database(m_name, false).close();
        QSqlDatabase::removeDatabase(m_name);
    }
    OtherProgram(const OtherProgram &) = delete;
    OtherProgram &operator=(const OtherProgram &) = delete;

    QSqlDatabase database() const { return QSqlDatabase::database(m_name, false); }

    // Each lock is held until releaseLock() or until this object is destroyed.
    // Destroying it closes the connection, which rolls the transaction back.
    // The write lock that `BEGIN IMMEDIATE` takes in sqlite3.
    [[nodiscard]] bool holdWriteLock() { return QSqlQuery(database()).exec(QStringLiteral("BEGIN IMMEDIATE")); }
    // A reader partway through a read transaction. Its snapshot stops a checkpoint
    // from finishing. In rollback-journal mode, its shared lock also blocks every write.
    [[nodiscard]] bool holdReadLock()
    {
        QSqlQuery q(database());
        return q.exec(QStringLiteral("BEGIN")) && q.exec(QStringLiteral("SELECT count(*) FROM sqlite_master")) && q.next();
    }
    // The lock that `BEGIN EXCLUSIVE` takes. It blocks reads too, but only in rollback-journal mode
    // (`PRAGMA journal_mode = DELETE`): a library in WAL mode can be read while it's written.
    [[nodiscard]] bool holdExclusiveLock() { return QSqlQuery(database()).exec(QStringLiteral("BEGIN EXCLUSIVE")); }
    bool releaseLock() { return QSqlQuery(database()).exec(QStringLiteral("ROLLBACK")); }

private:
    QString m_name;
};

// Takes the library out of WAL mode, so that another program's lock blocks reads (holdExclusiveLock) or a
// reader blocks writes.
[[nodiscard]] inline bool useRollbackJournal(const visualis::Library &library)
{
    QSqlQuery q(library.database());
    return q.exec(QStringLiteral("PRAGMA journal_mode = DELETE")) && q.next()
        && q.value(0).toString().compare(QLatin1String("delete"), Qt::CaseInsensitive) == 0;
}

// Fails unless `ms` shows that nothing waited on another program's lock. `ms` is an
// elapsed time or the longest stall. A write that waited would take the whole busy timeout
// (#90). Reads `ms` once, so the printed time is the one that failed. This is a macro because
// QVERIFY must run in the test function itself.
#define QVERIFY_DIDNT_WAIT_ON_LOCK(ms)                                                           \
    do {                                                                                         \
        const qint64 tookMs_ = (ms);                                                             \
        QVERIFY2(tookMs_ < visualis::Library::kBusyTimeoutMs / 2,                                \
                 qPrintable(QStringLiteral("%1 = %2 ms; a wait on the lock takes %3 ms")         \
                                .arg(QStringLiteral(#ms))                                        \
                                .arg(tookMs_)                                                    \
                                .arg(visualis::Library::kBusyTimeoutMs)));                       \
    } while (false)
