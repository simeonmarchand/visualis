#pragma once

#include "scripture/bundledsource.h"
#include "scripture/usfx.h"

#include <QFile>
#include <QSqlDatabase>
#include <QSqlError>

// A synthetic test translation: "<abbrev> Test Bible", public domain.
inline visualis::BundledTranslation testTranslation(const QString &abbrev)
{
    return {abbrev, abbrev + QStringLiteral(" Test Bible"), QStringLiteral("public_domain"), abbrev, QString(),
            QStringLiteral("test_usfx.xml")};
}

// Writes each {abbrev, verses} in turn, as testTranslation(abbrev), into a fresh bibles.sqlite at
// `path`. Returns an error, also logged, or empty. Its connection is removed on every path, so a
// failed build can't collide with the next one.
inline QString writeTestBibles(const QString &path, const QList<std::pair<QString, visualis::UsfxImport>> &bibles)
{
    const QString connection = QStringLiteral("test-bibles");
    QFile::remove(path);
    QString error;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(path);
        if (!db.open()) {
            error = QStringLiteral("couldn't open %1: %2").arg(path, db.lastError().text());
        } else {
            for (const auto &[abbrev, imported] : bibles) {
                error = visualis::writeBundledTranslation(db, testTranslation(abbrev), imported);
                if (!error.isEmpty())
                    break;
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    if (!error.isEmpty())
        qWarning().noquote() << error;
    return error;
}

// Writes the USFX file `usfxPath` as each of `abbrevs` into a fresh bibles.sqlite at `path`.
// Returns `path`, or an empty string when the file can't be read or written.
inline QString writeTestBiblesFrom(const QString &path, const QString &usfxPath, const QStringList &abbrevs)
{
    QList<std::pair<QString, visualis::UsfxImport>> bibles;
    for (const QString &abbrev : abbrevs) {
        QFile f(usfxPath);
        if (!f.open(QIODevice::ReadOnly))
            return {};
        bibles.append({abbrev, visualis::importUsfx(f)});
    }
    return writeTestBibles(path, bibles).isEmpty() ? path : QString();
}
