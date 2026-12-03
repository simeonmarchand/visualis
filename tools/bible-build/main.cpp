// bible-build <downloads> <bibles.sqlite>: builds the bundled Bibles database from the USFX files
// scripts/fetch-bibles.sh downloaded (spec section 1.1, ADR 0003). CMake runs it when the
// downloads are present; the result goes in the app bundle's Resources.

#include "scripture/books.h"
#include "scripture/bundledsource.h"
#include "scripture/usfx.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTextStream>

using namespace visualis;

namespace {

struct Source {
    const char *ebibleId;   // eBible.org's name for it: <id>_usfx.xml
    BundledTranslation translation;
};

// The license checks behind each line are on #202 and in THIRD_PARTY_NOTICES.
QList<Source> sources()
{
    return {
        {"eng-kjv2006", {"KJV", "King James Version", "public_domain", "KJV", "", ""}},
        {"engbsb", {"BSB", "Berean Standard Bible", "public_domain", "BSB", "", ""}},
        {"eng-web", {"WEB", "World English Bible", "public_domain", "WEB", "", ""}},
        // CC BY-SA 4.0. lsvbible.com asks that whole books or Bibles name the LSV and Covenant Press.
        {"englsv", {"LSV", "Literal Standard Version", "open_license", "LSV",
                    "Literal Standard Version (LSV), © 2020 Covenant Press. Licensed under CC BY-SA 4.0.", ""}},
    };
}

QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}

// The 66-book canon only (the deuterocanon is out of scope, spec "Non-goals"). Fails when a
// canon book is missing, so a changed download can't quietly ship a short Bible.
QString keepCanon(UsfxImport &imported)
{
    imported.verses.removeIf([](const UsfxVerse &v) { return !scriptureBookByCode(v.book); });
    QSet<QString> found;
    for (const UsfxVerse &v : std::as_const(imported.verses))
        found.insert(v.book);
    QStringList missing;
    for (const ScriptureBook &b : scriptureBooks())
        if (!found.contains(QString::fromLatin1(b.code)))
            missing << QString::fromLatin1(b.code);
    return missing.isEmpty() ? QString() : QStringLiteral("missing books: %1").arg(missing.join(u' '));
}

QString build(const QString &downloads, const QString &out)
{
    QFile::remove(out);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("build"));
    db.setDatabaseName(out);
    if (!db.open())
        return QStringLiteral("can't create %1").arg(out);
    for (const Source &s : sources()) {
        BundledTranslation t = s.translation;
        t.source = QStringLiteral("%1_usfx.xml").arg(QLatin1String(s.ebibleId));
        QFile file(QDir(downloads).filePath(QStringLiteral("%1/%2").arg(QLatin1String(s.ebibleId), t.source)));
        if (!file.open(QIODevice::ReadOnly))
            return QStringLiteral("%1: can't read %2; run scripts/fetch-bibles.sh").arg(t.abbrev, file.fileName());
        UsfxImport imported = importUsfx(file);
        if (!imported.ok())
            return QStringLiteral("%1: %2").arg(file.fileName(), imported.error);
        if (const QString e = keepCanon(imported); !e.isEmpty())
            return QStringLiteral("%1: %2").arg(t.abbrev, e);
        if (const QString e = writeBundledTranslation(db, t, imported); !e.isEmpty())
            return QStringLiteral("%1: %2").arg(t.abbrev, e);

        int merged = 0, empty = 0, titles = 0;
        for (const UsfxVerse &v : std::as_const(imported.verses)) {
            merged += v.verseEnd > v.verse;
            empty += v.verse > 0 && v.text.isEmpty();
            titles += v.verse == 0;
        }
        QTextStream(stdout) << t.abbrev << ": " << imported.verses.size() - titles << " verses (" << merged
                            << " merged, " << empty << " left out), " << titles << " psalm titles\n";
    }
    QSqlQuery(db).exec(QStringLiteral("VACUUM"));
    db.close();
    return {};
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList args = app.arguments();
    if (args.size() != 3) {
        err() << "usage: bible-build <downloads folder> <bibles.sqlite>\n";
        return 2;
    }
    // Written beside the target and renamed, so a failed build never leaves a partial database.
    const QString out = args[2];
    const QString partial = out + QStringLiteral(".partial");
    QString error = build(args[1], partial);
    QSqlDatabase::removeDatabase(QStringLiteral("build"));
    if (error.isEmpty()) {
        QFile::remove(out);
        if (!QFile::rename(partial, out))
            error = QStringLiteral("can't write %1").arg(out);
    }
    if (!error.isEmpty()) {
        QFile::remove(partial);
        err() << "bible-build: " << error << "\n";
        return 1;
    }
    return 0;
}
