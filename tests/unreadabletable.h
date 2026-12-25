#pragma once

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>

// Makes every read of a library's table fail for a reason other than a lock, until restore() is called.
class UnreadableTable
{
public:
    UnreadableTable(const QSqlDatabase &db, const QString &table) : m_db(db), m_table(table) {}
    [[nodiscard]] bool hide() { return rename(m_table, QStringLiteral("unreadable")); }
    [[nodiscard]] bool restore() { return rename(QStringLiteral("unreadable"), m_table); }

private:
    bool rename(const QString &from, const QString &to)
    {
        return QSqlQuery(m_db).exec(QStringLiteral("ALTER TABLE %1 RENAME TO %2").arg(from, to));
    }

    QSqlDatabase m_db;
    QString m_table;
};
