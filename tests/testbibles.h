#pragma once

#include "scripture/bundledsource.h"
#include "scripture/usfx.h"

#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QUuid>

// A translation for a synthetic test Bible: "<abbrev> Test Bible", public domain, built from `source`.
inline visualis::BundledTranslation testTranslation(const QString &abbrev, const QString &source)
{
    return {abbrev, abbrev + QStringLiteral(" Test Bible"), QStringLiteral("public_domain"), abbrev, QString(), source};
}

// Writes each {translation, verses} in turn into a fresh bibles.sqlite at `path`. Returns an
// error, or empty. The connection it opens is removed on every path, so a failed build doesn't
// leave one behind for the next.
inline QString writeTestBibles(const QString &path, const QList<std::pair<visualis::BundledTranslation, visualis::UsfxImport>> &bibles)
{
    QFile::remove(path);
    const QString connection = QStringLiteral("test-bibles-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QString error;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(path);
        if (!db.open()) {
            error = QStringLiteral("couldn't open %1: %2").arg(path, db.lastError().text());
        } else {
            for (const auto &[translation, imported] : bibles) {
                error = visualis::writeBundledTranslation(db, translation, imported);
                if (!error.isEmpty())
                    break;
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return error;
}
