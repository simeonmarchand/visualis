#include "library/songlibrary.h"
#include "scripture/biblelibrary.h"
#include "scripture/bundledsource.h"
#include "scripture/translationstore.h"
#include "scripture/usfx.h"

#include <QBuffer>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QtTest>

using namespace visualis;

namespace {

QVariantMap entry(const BibleLibrary &bibles, const QString &abbrev)
{
    for (const QVariant &t : bibles.translations())
        if (t.toMap().value("abbrev").toString() == abbrev)
            return t.toMap();
    return {};
}

} // namespace

class BibleLibraryTest : public QObject
{
    Q_OBJECT

    QTemporaryDir m_dir;
    int m_libraries = 0;

    // A bibles.sqlite holding the tiny synthetic fixture as each of `abbrevs`.
    QString buildBibles(const QStringList &abbrevs)
    {
        const QString path = m_dir.filePath(QStringLiteral("bibles-%1.sqlite").arg(++m_libraries));
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("build"));
            db.setDatabaseName(path);
            if (!db.open())
                return {};
            QFile f(QStringLiteral(FIXTURES_DIR "/scripture/tiny_usfx.xml"));
            if (!f.open(QIODevice::ReadOnly))
                return {};
            const UsfxImport imported = importUsfx(f);
            for (const QString &abbrev : abbrevs) {
                const BundledTranslation t{abbrev, abbrev + QStringLiteral(" Test Bible"), QStringLiteral("public_domain"),
                                           abbrev, QString(), QStringLiteral("test_usfx.xml")};
                if (!writeBundledTranslation(db, t, imported).isEmpty())
                    return {};
            }
        }
        QSqlDatabase::removeDatabase(QStringLiteral("build"));
        return path;
    }

    QString newLibrary() { return m_dir.filePath(QStringLiteral("library-%1").arg(++m_libraries)); }

private slots:
    void openingALibraryRegistersTheBundledTranslations()
    {
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        QVERIFY(songs.openLibrary(newLibrary()));
        QCOMPARE(bibles.translations().size(), 2);
        const QVariantMap kjv = entry(bibles, "KJV");
        QCOMPARE(kjv.value("bundled").toBool(), true);
        QCOMPARE(kjv.value("name").toString(), QStringLiteral("KJV Test Bible"));
        QVERIFY(!kjv.value("source").toString().isEmpty());
        QVERIFY(!kjv.value("status").toString().isEmpty());
        QVERIFY(bibles.status().isEmpty());
        QCOMPARE(TranslationStore(*songs.library()).list().size(), 2);
    }

    void missingBundledBiblesAreReportedAndTheAppGoesOn()
    {
        SongLibrary songs;
        BibleLibrary bibles(&songs, m_dir.filePath("nowhere/bibles.sqlite"));
        QVERIFY(songs.openLibrary(newLibrary()));
        QVERIFY(bibles.translations().isEmpty());
        QVERIFY2(bibles.status().contains("missing"), qPrintable(bibles.status()));
        QCOMPARE(bibles.defaultTranslation(), QStringLiteral("KJV"));
    }

    void theDefaultAndFallbackAreKeptInTheLibrary()
    {
        const QString folder = newLibrary();
        const QString path = buildBibles({"KJV", "BSB", "WEB"});
        {
            SongLibrary songs;
            BibleLibrary bibles(&songs, path);
            QVERIFY(songs.openLibrary(folder));
            QCOMPARE(bibles.defaultTranslation(), QStringLiteral("KJV"));
            QCOMPARE(bibles.fallbackTranslation(), QStringLiteral("BSB"));
            QSignalSpy changed(&bibles, &BibleLibrary::changed);
            QVERIFY(bibles.setDefaultTranslation("WEB"));
            QVERIFY(bibles.setFallbackTranslation("KJV"));
            QVERIFY(changed.size() >= 2);
            QVERIFY(!bibles.setDefaultTranslation("NIV"));
            QVERIFY(!bibles.status().isEmpty());
        }
        SongLibrary songs;
        BibleLibrary bibles(&songs, path);
        QVERIFY(songs.openLibrary(folder));
        QCOMPARE(bibles.defaultTranslation(), QStringLiteral("WEB"));
        QCOMPARE(bibles.fallbackTranslation(), QStringLiteral("KJV"));
    }

    void withNoLibraryNothingIsListedOrChanged()
    {
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV"}));
        QVERIFY(bibles.translations().isEmpty());
        QVERIFY(!bibles.setDefaultTranslation("KJV"));
    }

    // A library registered BSB under an earlier build; this one's bundle has no BSB. It's
    // listed as missing, isn't offered, and can't be chosen.
    void aBundledTranslationMissingFromThisBuildCantBeChosen()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
            QVERIFY(songs.openLibrary(folder));
        }
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "WEB"}));
        QVERIFY(songs.openLibrary(folder));
        QCOMPARE(entry(bibles, "BSB").value("ready").toBool(), false);
        QCOMPARE(entry(bibles, "KJV").value("ready").toBool(), true);
        // Still the church's choice, but the page says it isn't there.
        QCOMPARE(bibles.fallbackTranslation(), QStringLiteral("BSB"));
        QVERIFY2(bibles.status().contains("fallback"), qPrintable(bibles.status()));
        QVERIFY(!bibles.setFallbackTranslation("BSB"));
        QVERIFY(!bibles.setDefaultTranslation("BSB"));
        QVERIFY2(bibles.status().contains("BSB"), qPrintable(bibles.status()));
        QVERIFY(bibles.setFallbackTranslation("WEB"));
        QCOMPARE(bibles.fallbackTranslation(), QStringLiteral("WEB"));
    }

    void aDefaultMissingFromThisBuildIsReported()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
            QVERIFY(songs.openLibrary(folder));
            QVERIFY(bibles.setDefaultTranslation("WEB"));
            QVERIFY(bibles.status().isEmpty());
        }
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        QVERIFY(songs.openLibrary(folder));
        QCOMPARE(bibles.defaultTranslation(), QStringLiteral("WEB"));
        QVERIFY2(bibles.status().contains("default") && bibles.status().contains("WEB"), qPrintable(bibles.status()));
    }

    void twoSkippedBundledTranslationsAreNamedTogether()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            for (const char *abbrev : {"BSB", "WEB"}) {
                BibleTranslation mine;
                mine.abbrev = QString::fromLatin1(abbrev);
                mine.name = QStringLiteral("The church's own");
                mine.source = QStringLiteral("pasted");
                mine.licenseBasis = QStringLiteral("quotation_limits");
                mine.attributionShort = mine.abbrev;
                QVERIFY(TranslationStore(*songs.library()).save(mine).ok);
            }
        }
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB", "WEB"}));
        QVERIFY(songs.openLibrary(folder));
        QVERIFY2(bibles.status().contains("BSB, WEB weren't added"), qPrintable(bibles.status()));
    }

    void aBundledTranslationSkippedForTheChurchsOwnIsNamed()
    {
        const QString folder = newLibrary();
        {
            SongLibrary songs;
            QVERIFY(songs.openLibrary(folder));
            BibleTranslation mine;
            mine.abbrev = QStringLiteral("BSB");
            mine.name = QStringLiteral("The church's own");
            mine.source = QStringLiteral("pasted");
            mine.licenseBasis = QStringLiteral("quotation_limits");
            mine.attributionShort = QStringLiteral("BSB");
            QVERIFY(TranslationStore(*songs.library()).save(mine).ok);
        }
        SongLibrary songs;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        QVERIFY(songs.openLibrary(folder));
        QVERIFY2(bibles.status().contains("BSB"), qPrintable(bibles.status()));
        QCOMPARE(entry(bibles, "KJV").value("bundled").toBool(), true);
        QCOMPARE(entry(bibles, "BSB").value("bundled").toBool(), false);
    }
};

QTEST_MAIN(BibleLibraryTest)
#include "tst_biblelibrary.moc"
