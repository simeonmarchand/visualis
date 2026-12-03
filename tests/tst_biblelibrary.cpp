#include "library/servicelist.h"
#include "library/songlibrary.h"
#include "live/livestate.h"
#include "service/servicestore.h"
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

    // Saves a service holding one scripture item for `reference` and opens it in `services`.
    static void openReading(SongLibrary &songs, ServiceList &services, const QString &reference)
    {
        ServiceItem item;
        item.id = QUuid::createUuid();
        item.kind = ServiceItem::Kind::Scripture;
        item.title = QStringLiteral("Scripture Reading: %1").arg(reference);
        item.body = reference;
        Service service;
        service.title = QStringLiteral("Sunday");
        service.date = QDate(2026, 12, 6);
        service.items = {item};
        QVERIFY(ServiceStore(*songs.library()).save(service).ok);
        QVERIFY(services.openService(service.id.toString(QUuid::WithoutBraces)));
    }

    static QString itemWarnings(const ServiceList &services)
    {
        return services.items().value(0).toMap().value("warnings").toString();
    }

private slots:
    // #205: a scripture item in a service shows its passage in the church's default
    // translation, split into slides, each with its reference and attribution.
    void aReadingInAServiceShowsItsPassage()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        openReading(songs, services, QStringLiteral("Acts 8:36-38"));

        QVERIFY2(itemWarnings(services).isEmpty(), qPrintable(itemWarnings(services)));
        QCOMPARE(services.items().value(0).toMap().value("hasSlides").toBool(), true);
        const QVariantList slides = services.slidesFor(0);
        QCOMPARE(slides.size(), 1);   // three short verses fit on one
        const QVariantMap slide = slides[0].toMap();
        QCOMPARE(slide.value("groupLabel").toString(), QStringLiteral("Acts 8:36–38"));
        QCOMPARE(slide.value("text").toString(), QStringLiteral("36 A verse. 37 38 Then words of red said he."));
        const Content content = slide.value("content").value<Content>();
        QCOMPARE(content.regions.value("reference").text, QStringLiteral("Acts 8:36–38"));
        QCOMPARE(content.regions.value("attribution").text, QStringLiteral("KJV"));
        QVERIFY(content.regions.value("main").text.contains("<i>of</i>"));   // KJV italics

        // Going live shows it; the song it made is what the journal keeps.
        QVERIFY(services.goLive(0));
        QCOMPARE(live.content(), content);
        QCOMPARE(live.song().groups.value(0).regionText.value("reference"), QStringLiteral("Acts 8:36–38"));

        // Another default translation shows on the next look.
        QVERIFY(bibles.setDefaultTranslation("BSB"));
        QCOMPARE(services.slidesFor(0).value(0).toMap().value("content").value<Content>().regions.value("attribution").text,
                 QStringLiteral("BSB"));
    }

    // A default translation the bundle hasn't got falls back to the fallback, and says so.
    void aDefaultThatCantShowFallsBack()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, buildBibles({"KJV", "BSB"}));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        BibleTranslation pasted;
        pasted.abbrev = QStringLiteral("NIV");
        pasted.name = QStringLiteral("Pasted");
        pasted.source = QStringLiteral("pasted");
        pasted.licenseBasis = QStringLiteral("quotation_limits");
        pasted.attributionShort = QStringLiteral("NIV");
        QVERIFY(TranslationStore(*songs.library()).save(pasted).ok);
        QVERIFY(TranslationStore(*songs.library()).setDefaultTranslation("NIV").ok);
        openReading(songs, services, QStringLiteral("Acts 8:36"));

        const Content content = services.slidesFor(0).value(0).toMap().value("content").value<Content>();
        QCOMPARE(content.regions.value("attribution").text, QStringLiteral("BSB"));
        QVERIFY2(itemWarnings(services).contains("BSB"), qPrintable(itemWarnings(services)));
    }

    // Without the bundled Bibles a reading has no slides and says why; the service still opens.
    void withoutTheBiblesAReadingSaysWhy()
    {
        SongLibrary songs;
        LiveState live;
        BibleLibrary bibles(&songs, m_dir.filePath("nowhere/bibles.sqlite"));
        ServiceList services(&songs, &live);
        services.followBibles(&bibles);
        QVERIFY(songs.openLibrary(newLibrary()));
        openReading(songs, services, QStringLiteral("Acts 8:36"));
        QVERIFY(services.slidesFor(0).isEmpty());
        QVERIFY2(itemWarnings(services).contains("missing"), qPrintable(itemWarnings(services)));
    }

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
